#pragma once

#include "glviz/window.hpp"

#include <cstdint>
#include <expected>
#include <string_view>
#include <utility>

namespace glviz {

enum class GlKind : std::uint8_t { kBuffer, kVertexArray, kFramebuffer, kRenderbuffer, kTexture, kProgram };

namespace detail {

/// One OpenGL object name that is deleted on destruction. Move-only. All calls on the Window's thread.
/// Like Texture, it remembers which GL context created the name: when that Window is gone the name is gone too, so the
/// object reads as empty() and its destructor deletes nothing.
class GlName {
 public:
  explicit GlName(GlKind kind) noexcept : kind_{kind} {}
  GlName(GlName&& other) noexcept
      : kind_{other.kind_}, id_{std::exchange(other.id_, 0)}, generation_{std::exchange(other.generation_, 0)} {}
  GlName& operator=(GlName&& other) noexcept;
  GlName(const GlName&) = delete;
  GlName& operator=(const GlName&) = delete;
  ~GlName() { reset(); }

  /// Makes a new name (an old one is deleted first). False when no Window exists.
  [[nodiscard]] bool create();
  void reset();
  /// The GL name, or 0 when empty or when its context is gone.
  [[nodiscard]] std::uint32_t id() const noexcept;

 private:
  GlKind kind_;
  std::uint32_t id_ = 0;
  unsigned long long generation_ = 0;  // context the GL name belongs to
};

}  // namespace detail

/// A buffer, vertex array, framebuffer, renderbuffer or texture name. Default constructed it is empty.
template <GlKind Kind>
class GlObject {
  static_assert(Kind != GlKind::kProgram, "use Program for GLSL programs");

 public:
  [[nodiscard]] bool create() { return name_.create(); }
  void reset() { name_.reset(); }
  [[nodiscard]] std::uint32_t id() const noexcept { return name_.id(); }
  [[nodiscard]] bool empty() const noexcept { return id() == 0; }

 private:
  detail::GlName name_{Kind};
};

using Buffer = GlObject<GlKind::kBuffer>;
using VertexArray = GlObject<GlKind::kVertexArray>;
using Framebuffer = GlObject<GlKind::kFramebuffer>;
using Renderbuffer = GlObject<GlKind::kRenderbuffer>;
using ColorTexture = GlObject<GlKind::kTexture>;  ///< A GL texture name for render targets (see Texture for uploads).

/// A linked GLSL program (use `#version 140`).
class Program {
 public:
  /// Compiles and links. On failure the program stays empty and the error holds the GL info log.
  [[nodiscard]] std::expected<void, Error> link(std::string_view vertexSource, std::string_view fragmentSource);

  void reset() { name_.reset(); }
  [[nodiscard]] std::uint32_t id() const noexcept { return name_.id(); }
  [[nodiscard]] bool empty() const noexcept { return id() == 0; }
  /// -1 when the program has no such active attribute or uniform.
  [[nodiscard]] int attribLocation(const char* name) const;
  [[nodiscard]] int uniformLocation(const char* name) const;

 private:
  detail::GlName name_{GlKind::kProgram};
};

}  // namespace glviz
