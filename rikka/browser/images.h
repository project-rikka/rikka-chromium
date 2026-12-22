#ifndef RIKKA_BROWSER_IMAGES_H_
#define RIKKA_BROWSER_IMAGES_H_

#include <string>

namespace gfx {
class ImageSkia;
}  // namespace gfx

namespace rikka {

// The image as a PNG at twice its size, empty if it has no pixels.
std::string EncodeImage(const gfx::ImageSkia& image);

}  // namespace rikka

#endif  // RIKKA_BROWSER_IMAGES_H_
