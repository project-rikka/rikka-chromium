#include "rikka/ozone/gpu/canvas.h"

#include <sys/mman.h>
#include <unistd.h>

#include <utility>

#include "base/files/scoped_file.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/logging.h"
#include "base/memory/raw_ptr_exclusion.h"
#include "base/memory/raw_ref.h"
#include "base/posix/eintr_wrapper.h"
#include "skia/ext/legacy_display_globals.h"
#include "third_party/skia/include/core/SkCanvas.h"
#include "third_party/skia/include/core/SkImageInfo.h"
#include "third_party/skia/include/core/SkPixmap.h"
#include "third_party/skia/include/core/SkSurface.h"
#include "third_party/skia/include/core/SkSurfaceProps.h"
#include "ui/gfx/frame_data.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/vsync_provider.h"

namespace rikka {

namespace {

// One on the screen, one on its way there.
constexpr size_t kBuffers = 2;

SkImageInfo InfoOf(const gfx::Size& size) {
  return SkImageInfo::Make(size.width(), size.height(), kBGRA_8888_SkColorType,
                           kPremul_SkAlphaType);
}

}  // namespace

class Canvas::Buffer {
 public:
  static std::unique_ptr<Buffer> Create(Surface& surface, const gfx::Size& size) {
    const SkImageInfo info = InfoOf(size);
    const size_t length = info.computeMinByteSize();
    base::ScopedFD memory(memfd_create("rikka-surface", MFD_CLOEXEC | MFD_ALLOW_SEALING));
    if (!memory.is_valid() ||
        HANDLE_EINTR(ftruncate(memory.get(), static_cast<off_t>(length))) != 0) {
      PLOG(ERROR) << "failed to allocate a buffer";
      return nullptr;
    }
    void* pixels = mmap(nullptr, length, PROT_READ | PROT_WRITE, MAP_SHARED, memory.get(), 0);
    if (pixels == MAP_FAILED) {
      PLOG(ERROR) << "failed to map a buffer";
      return nullptr;
    }
    auto buffer = std::unique_ptr<Buffer>(new Buffer(surface, info, pixels, length));

    engine::FromSurface message;
    message.mutable_buffer()->set_buffer(buffer->id());
    message.mutable_buffer()->set_width(static_cast<uint32_t>(size.width()));
    message.mutable_buffer()->set_height(static_cast<uint32_t>(size.height()));
    Packet packet;
    engine::SurfaceBuffer::Memory* shared = message.mutable_buffer()->mutable_memory();
    shared->set_fd(packet.Attach(std::move(memory)));
    shared->set_stride(static_cast<uint32_t>(info.minRowBytes()));
    surface.Register(message, std::move(packet));
    return buffer;
  }

  ~Buffer() {
    surface_->Drop(id_);
    munmap(pixels_, length_);
  }

  uint32_t id() const { return id_; }
  void AddDamage(const gfx::Rect& damage) { damage_.Union(damage); }

  void TakeOver(SkSurface& picture) {
    const SkIRect area = gfx::RectToSkIRect(damage_);
    SkPixmap part;
    if (SkPixmap(info_, pixels_, info_.minRowBytes()).extractSubset(&part, area)) {
      picture.readPixels(part, area.x(), area.y());
    }
    damage_ = gfx::Rect();
  }

 private:
  Buffer(Surface& surface, const SkImageInfo& info, void* pixels, size_t length)
      : surface_(surface),
        id_(Surface::NextBufferId()),
        info_(info),
        pixels_(pixels),
        length_(length),
        damage_(info.width(), info.height()) {}

  const raw_ref<Surface> surface_;
  const uint32_t id_;
  const SkImageInfo info_;
  // Mapped memory, which no allocator owns.
  RAW_PTR_EXCLUSION void* const pixels_;
  const size_t length_;
  // What changed since the buffer was last drawn; all of it at first.
  gfx::Rect damage_;
};

Canvas::Canvas(SurfaceConnector& connector, gfx::AcceleratedWidget widget)
    : surface_(connector, widget) {}

Canvas::~Canvas() = default;

SkCanvas* Canvas::GetCanvas() {
  return picture_->getCanvas();
}

void Canvas::ResizeCanvas(const gfx::Size& viewport_size, float scale) {
  if (viewport_size == size_) {
    return;
  }
  size_ = viewport_size;
  const SkSurfaceProps properties = skia::LegacyDisplayGlobals::GetSkSurfaceProps();
  picture_ = SkSurfaces::Raster(InfoOf(size_), &properties);
  // Frames of the earlier size are no longer awaited.
  weak_factory_.InvalidateWeakPtrs();
  if (on_swapped_) {
    std::move(on_swapped_).Run(size_);
  }
  drawn_.reset();
  latched_.reset();
  buffers_.clear();
  for (size_t index = 0; index < kBuffers; ++index) {
    if (std::unique_ptr<Buffer> buffer = Buffer::Create(surface_, size_)) {
      buffers_.push_back(std::move(buffer));
    }
  }
}

void Canvas::PresentCanvas(const gfx::Rect& damage) {
  if (buffers_.size() != kBuffers) {
    return;
  }
  for (std::unique_ptr<Buffer>& buffer : buffers_) {
    buffer->AddDamage(damage);
  }
  const size_t next = latched_ ? (*latched_ + 1) % kBuffers : 0;
  buffers_[next]->TakeOver(*picture_);
  drawn_ = next;
  damage_ = damage;
}

void Canvas::OnSwapBuffers(SwapBuffersCallback swap_ack_callback, gfx::FrameData data) {
  if (!drawn_) {
    std::move(swap_ack_callback).Run(size_);
    return;
  }
  on_swapped_ = std::move(swap_ack_callback);
  const size_t buffer = *std::exchange(drawn_, std::nullopt);

  engine::FromSurface message;
  engine::SurfaceFrame* frame = message.mutable_frame();
  frame->set_buffer(buffers_[buffer]->id());
  frame->mutable_crop()->set_width(static_cast<uint32_t>(size_.width()));
  frame->mutable_crop()->set_height(static_cast<uint32_t>(size_.height()));
  frame->mutable_damage()->set_x(damage_.x());
  frame->mutable_damage()->set_y(damage_.y());
  frame->mutable_damage()->set_width(static_cast<uint32_t>(damage_.width()));
  frame->mutable_damage()->set_height(static_cast<uint32_t>(damage_.height()));
  surface_.Show(std::move(message), gfx::GpuFenceHandle(),
                base::BindOnce(&Canvas::OnLatched, weak_factory_.GetWeakPtr(), buffer),
                base::DoNothing());
}

void Canvas::OnLatched(size_t buffer, bool taken, gfx::GpuFenceHandle release) {
  latched_ = buffer;
  if (on_swapped_) {
    std::move(on_swapped_).Run(size_);
  }
}

std::unique_ptr<gfx::VSyncProvider> Canvas::CreateVSyncProvider() {
  return nullptr;
}

bool Canvas::SupportsAsyncBufferSwap() const {
  return true;
}

int Canvas::MaxFramesPending() const {
  return 1;
}

}  // namespace rikka
