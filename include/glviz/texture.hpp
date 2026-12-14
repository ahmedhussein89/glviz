#pragma once

#include <imgui.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace glviz {

enum class PixelFormat : std::uint8_t { kGray8, kRgb8, kBgr8, kRgba8 };

/// Non-owning view of an 8-bit row-major image.
/// From a cv::Mat: {.data = m.data, .width = m.cols, .height = m.rows, .stride = m.step, .format = kGray8 or kBgr8}.
struct ImageView {
  const std::uint8_t* data = nullptr;
  int width = 0;
  int height = 0;
  std::size_t stride = 0;  ///< Bytes per row. 0 means tightly packed.
  PixelFormat format = PixelFormat::kGray8;
};

/// An RGBA8 OpenGL texture that ImGui can draw.
/// Needs a live Window (the GL context). A Texture may outlive its Window: it then holds no GPU resource and reads as
/// empty() (also after a new Window exists, until the next upload()), its destructor skips glDeleteTextures, and
/// upload() returns false until a new Window exists.
class Texture {
 public:
  Texture() = default;
  Texture(Texture&& other) noexcept;
  Texture& operator=(Texture&& other) noexcept;
  Texture(const Texture&) = delete;
  Texture& operator=(const Texture&) = delete;
  ~Texture();

  /// Copies the image into the texture (converted to RGBA on the CPU; OpenGL 3.1 has no texture swizzle).
  /// Reallocates GPU storage only when the size changes. Returns false (texture unchanged) if the view is empty or its
  /// stride is invalid, or no Window exists.
  [[nodiscard]] bool upload(const ImageView& image);

  [[nodiscard]] ImTextureID id() const;
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }
  [[nodiscard]] bool empty() const;

 private:
  void release();
  [[nodiscard]] bool live() const;  // holds a GL name of the current context

  std::uint32_t id_ = 0;
  unsigned long long generation_ = 0;  // context the GL name belongs to
  int width_ = 0;
  int height_ = 0;
  std::vector<std::uint8_t> rgba_;  // reused conversion buffer
};

/// True when the row stride can hold one row of pixels (0 means tightly packed).
[[nodiscard]] bool isValidStride(const ImageView& image);

/// Converts any supported format to tightly packed RGBA8 (exposed for tests). Expects isValidStride(image).
void toRgba(const ImageView& image, std::vector<std::uint8_t>& rgba);

}  // namespace glviz
