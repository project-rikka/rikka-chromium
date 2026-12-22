#include "rikka/browser/images.h"

#include <cstdint>
#include <optional>
#include <vector>

#include "ui/gfx/codec/png_codec.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_skia_rep.h"

namespace rikka {

namespace {

constexpr float kScale = 2.0f;

}  // namespace

std::string EncodeImage(const gfx::ImageSkia& image) {
  if (image.isNull()) {
    return std::string();
  }
  const std::optional<std::vector<uint8_t>> encoded = gfx::PNGCodec::FastEncodeBGRASkBitmap(
      image.GetRepresentation(kScale).GetBitmap(), /*discard_transparency=*/false);
  return encoded ? std::string(encoded->begin(), encoded->end()) : std::string();
}

}  // namespace rikka
