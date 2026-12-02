#include "glviz/texture.hpp"

#include <glbinding/gl31/gl.h>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace glviz {

namespace {

std::size_t channel_count(PixelFormat format) {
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

}  // namespace

void to_rgba(const ImageView& image, std::vector<std::uint8_t>& rgba) {
  const auto width = static_cast<std::size_t>(image.width);
  const auto height = static_cast<std::size_t>(image.height);
  const std::size_t channels = channel_count(image.format);
  const std::size_t stride = image.stride == 0 ? width * channels : image.stride;
  rgba.resize(width * height * 4);

  for (std::size_t y = 0; y < height; ++y) {
    const std::uint8_t* src = image.data + y * stride;
    std::uint8_t* dst = rgba.data() + y * width * 4;
    for (std::size_t x = 0; x < width; ++x, src += channels, dst += 4) {
      switch (image.format) {
        case PixelFormat::kGray8:
          dst[0] = dst[1] = dst[2] = src[0];
          dst[3] = 255;
          break;
        case PixelFormat::kRgb8:
          dst[0] = src[0];
          dst[1] = src[1];
          dst[2] = src[2];
          dst[3] = 255;
          break;
        case PixelFormat::kBgr8:
          dst[0] = src[2];
          dst[1] = src[1];
          dst[2] = src[0];
          dst[3] = 255;
          break;
        case PixelFormat::kRgba8:
          dst[0] = src[0];
          dst[1] = src[1];
          dst[2] = src[2];
          dst[3] = src[3];
          break;
      }
    }
  }
}

Texture::Texture(Texture&& other) noexcept
    : id_{std::exchange(other.id_, 0)},
      width_{std::exchange(other.width_, 0)},
      height_{std::exchange(other.height_, 0)},
      rgba_{std::move(other.rgba_)} {}

Texture& Texture::operator=(Texture&& other) noexcept {
  if (this != &other) {
    release();
    id_ = std::exchange(other.id_, 0);
    width_ = std::exchange(other.width_, 0);
    height_ = std::exchange(other.height_, 0);
    rgba_ = std::move(other.rgba_);
  }
  return *this;
}

Texture::~Texture() { release(); }

void Texture::release() {
  if (id_ != 0) {
    const gl::GLuint id = id_;
    gl31::glDeleteTextures(1, &id);
    id_ = 0;
  }
  width_ = 0;
  height_ = 0;
}

bool Texture::upload(const ImageView& image) {
  using namespace gl31;  // NOLINT(google-build-using-namespace): glbinding's OpenGL 3.1 API

  if (image.data == nullptr || image.width <= 0 || image.height <= 0) {
    return false;
  }
  to_rgba(image, rgba_);

  const bool reallocate = id_ == 0 || image.width != width_ || image.height != height_;
  if (id_ == 0) {
    GLuint id = 0;
    glGenTextures(1, &id);
    id_ = id;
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
