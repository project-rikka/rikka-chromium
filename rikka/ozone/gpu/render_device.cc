#include "rikka/ozone/gpu/render_device.h"

#include <drm_fourcc.h>
#include <fcntl.h>
#include <gbm.h>
#include <stdlib.h>

#include <string_view>
#include <utility>

#include "base/files/scoped_file.h"
#include "base/logging.h"
#include "base/posix/eintr_wrapper.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "ui/gfx/linux/drm_util_linux.h"
#include "ui/gfx/linux/gbm_buffer.h"
#include "ui/gfx/linux/gbm_defines.h"
#include "ui/gfx/linux/gbm_device.h"
#include "ui/gfx/linux/gbm_wrapper.h"

namespace rikka {

namespace {

constexpr char kNodeVariable[] = "RIKKA_ENGINE_RENDER_NODE";
constexpr char kFormatsVariable[] = "RIKKA_ENGINE_FORMATS";

std::map<uint32_t, std::vector<uint64_t>> ParseFormats(std::string_view list) {
  std::map<uint32_t, std::vector<uint64_t>> formats;
  for (std::string_view entry :
       base::SplitStringPiece(list, ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    const std::vector<std::string_view> parts =
        base::SplitStringPiece(entry, ":", base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL);
    uint32_t format = 0;
    uint64_t modifier = 0;
    if (parts.size() == 2 && base::HexStringToUInt(parts[0], &format) &&
        base::HexStringToUInt64(parts[1], &modifier)) {
      formats[format].push_back(modifier);
    } else {
      LOG(ERROR) << "ignored `" << entry << "` in " << kFormatsVariable;
    }
  }
  return formats;
}

}  // namespace

RenderDevice& RenderDevice::Get() {
  static base::NoDestructor<RenderDevice> device;
  return *device;
}

RenderDevice::RenderDevice() {
  if (const char* node = getenv(kNodeVariable)) {
    node_ = node;
  }
  if (const char* formats = getenv(kFormatsVariable)) {
    modifiers_ = ParseFormats(formats);
  }
}

RenderDevice::~RenderDevice() = default;

bool RenderDevice::Supports(viz::SharedImageFormat format) const {
  return !node_.empty() &&
         modifiers_.contains(
             static_cast<uint32_t>(ui::GetFourCCFormatFromSharedImageFormat(format)));
}

void RenderDevice::Open() {
  if (!is_available() || gbm_) {
    return;
  }
  base::ScopedFD node(HANDLE_EINTR(open(node_.c_str(), O_RDWR | O_CLOEXEC)));
  if (!node.is_valid()) {
    PLOG(ERROR) << "failed to open " << node_;
    return;
  }
  // The device keeps the descriptor for the life of the process.
  gbm_ = ui::CreateGbmDevice(node.release());
  if (!gbm_) {
    LOG(ERROR) << "failed to allocate buffers on " << node_;
  }
}

std::unique_ptr<ui::GbmBuffer> RenderDevice::Allocate(const gfx::Size& size,
                                                      viz::SharedImageFormat format,
                                                      uint32_t gbm_flags) const {
  if (!gbm_) {
    return nullptr;
  }
  const uint32_t fourcc =
      static_cast<uint32_t>(ui::GetFourCCFormatFromSharedImageFormat(format));
  auto known = modifiers_.find(fourcc);
  if (known == modifiers_.end()) {
    return nullptr;
  }
  if (gbm_flags & (GBM_BO_USE_LINEAR | GBM_BO_USE_FRONT_RENDERING)) {
    return gbm_->CreateBufferWithModifiers(fourcc, size, gbm_flags, {DRM_FORMAT_MOD_LINEAR});
  }
  return gbm_->CreateBufferWithModifiers(fourcc, size, gbm_flags, known->second);
}

}  // namespace rikka
