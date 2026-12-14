#include "glviz/texture.hpp"

#include "window_thread.hpp"

#include <glbinding/gl31/gl.h>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace glviz {

namespace {

std::size_t channelCount(PixelFormat format) {
  switch (format) {
    case PixelFormat::kGray8:
      return 1;
    case PixelFormat::kRgb8:
    case PixelFormat::kBgr8:
      return 3;
    case PixelFormat::kRgba8:
      return 4;
  }
  return 1;
}

/// Runs convert(srcPixel, dstPixel) over every pixel. The format is handled by the caller, outside the loops.
template <typename PixelConvert>
void forEachPixel(const ImageView& image, std::vector<std::uint8_t>& rgba, std::size_t channels, PixelConvert convert) {
  const auto width = static_cast<std::size_t>(image.width);
  const auto height = static_cast<std::size_t>(image.height);
  const std::size_t stride = image.stride == 0 ? width * channels : image.stride;

  for (std::size_t y = 0; y < height; ++y) {
    const std::uint8_t* src = image.data + y * stride;
    std::uint8_t* dst = rgba.data() + y * width * 4;
    for (std::size_t x = 0; x < width; ++x, src += channels, dst += 4) {
      convert(src, dst);
    }
  }
}

}  // namespace

bool isValidStride(const ImageView& image) {
  const std::size_t rowBytes = static_cast<std::size_t>(image.width) * channelCount(image.format);
  return image.stride == 0 || image.stride >= rowBytes;
}

void toRgba(const ImageView& image, std::vector<std::uint8_t>& rgba) {
  rgba.resize(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4);

  switch (image.format) {
    case PixelFormat::kGray8:
      forEachPixel(image, rgba, 1, [](const std::uint8_t* src, std::uint8_t* dst) {
        dst[0] = dst[1] = dst[2] = src[0];
        dst[3] = 255;
      });
      break;
    case PixelFormat::kRgb8:
      forEachPixel(image, rgba, 3, [](const std::uint8_t* src, std::uint8_t* dst) {
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
        dst[3] = 255;
      });
      break;
    case PixelFormat::kBgr8:
      forEachPixel(image, rgba, 3, [](const std::uint8_t* src, std::uint8_t* dst) {
        dst[0] = src[2];
        dst[1] = src[1];
        dst[2] = src[0];
        dst[3] = 255;
      });
      break;
    case PixelFormat::kRgba8:
      forEachPixel(image, rgba, 4, [](const std::uint8_t* src, std::uint8_t* dst) {
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
        dst[3] = src[3];
      });
      break;
  }
}

Texture::Texture(Texture&& other) noexcept
    : id_{std::exchange(other.id_, 0)},
      generation_{std::exchange(other.generation_, 0)},
      width_{std::exchange(other.width_, 0)},
      height_{std::exchange(other.height_, 0)},
      rgba_{std::move(other.rgba_)} {}

Texture& Texture::operator=(Texture&& other) noexcept {
  if (this != &other) {
    release();
    id_ = std::exchange(other.id_, 0);
    generation_ = std::exchange(other.generation_, 0);
    width_ = std::exchange(other.width_, 0);
    height_ = std::exchange(other.height_, 0);
    rgba_ = std::move(other.rgba_);
  }
  return *this;
}

Texture::~Texture() { release(); }

bool Texture::live() const { return id_ != 0 && generation_ == detail::contextGeneration(); }

ImTextureID Texture::id() const { return live() ? static_cast<ImTextureID>(id_) : ImTextureID{0}; }

bool Texture::empty() const { return !live(); }

void Texture::release() {
  // Delete only if the context that created the name is still the live one; otherwise the name is already gone.
  if (live()) {
    assert(detail::onWindowThread() && "Texture destroyed or reset off the Window's thread");
    const gl::GLuint id = id_;
    gl31::glDeleteTextures(1, &id);
  }
  id_ = 0;
  generation_ = 0;
  width_ = 0;
  height_ = 0;
}

bool Texture::upload(const ImageView& image) {
  using namespace gl31;  // NOLINT(google-build-using-namespace): glbinding's OpenGL 3.1 API

  const unsigned long long generation = detail::contextGeneration();
  if (generation == 0) return false;  // no Window: GL is not loaded
  assert(detail::onWindowThread() && "Texture::upload() called off the Window's thread");
  if (image.data == nullptr || image.width <= 0 || image.height <= 0 || !isValidStride(image)) {
    return false;
  }
  if (id_ != 0 && generation_ != generation) release();  // texture from a dead context
  toRgba(image, rgba_);

  const bool reallocate = id_ == 0 || image.width != width_ || image.height != height_;
  if (id_ == 0) {
    GLuint id = 0;
    glGenTextures(1, &id);
    id_ = id;
    generation_ = generation;
    glBindTexture(GL_TEXTURE_2D, id_);
    // Minify smoothly; magnify with nearest so single pixels stay visible when zoomed in.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_NEAREST));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, static_cast<GLint>(GL_CLAMP_TO_EDGE));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, static_cast<GLint>(GL_CLAMP_TO_EDGE));
  } else {
    glBindTexture(GL_TEXTURE_2D, id_);
  }

  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);  // RGBA8 rows are always 4-byte aligned
  if (reallocate) {
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width, image.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba_.data());
    width_ = image.width;
    height_ = image.height;
  } else {
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width_, height_, GL_RGBA, GL_UNSIGNED_BYTE, rgba_.data());
  }
  glBindTexture(GL_TEXTURE_2D, 0);
  return true;
}

}  // namespace glviz
