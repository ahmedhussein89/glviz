#include "glviz/gl_objects.hpp"

#include "window_thread.hpp"

#include <glbinding/gl31/gl.h>

#include <algorithm>
#include <cassert>
#include <expected>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace glviz {

namespace detail {

GlName& GlName::operator=(GlName&& other) noexcept {
  if (this != &other) {
    reset();
    kind_ = other.kind_;
    id_ = std::exchange(other.id_, 0);
    generation_ = std::exchange(other.generation_, 0);
  }
  return *this;
}

std::uint32_t GlName::id() const noexcept { return generation_ == contextGeneration() ? id_ : 0; }

bool GlName::create() {
  using namespace gl31;  // NOLINT(google-build-using-namespace): glbinding's OpenGL 3.1 API

  reset();
  const unsigned long long generation = contextGeneration();
  if (generation == 0) return false;  // no Window: GL is not loaded
  assert(onWindowThread() && "GL object created off the Window's thread");
  GLuint name = 0;
  switch (kind_) {
    case GlKind::kBuffer:
      glGenBuffers(1, &name);
      break;
    case GlKind::kVertexArray:
      glGenVertexArrays(1, &name);
      break;
    case GlKind::kFramebuffer:
      glGenFramebuffers(1, &name);
      break;
    case GlKind::kRenderbuffer:
      glGenRenderbuffers(1, &name);
      break;
    case GlKind::kTexture:
      glGenTextures(1, &name);
      break;
    case GlKind::kProgram:
      name = glCreateProgram();
      break;
  }
  id_ = name;
  generation_ = generation;
  return name != 0;
}

void GlName::reset() {
  using namespace gl31;  // NOLINT(google-build-using-namespace): glbinding's OpenGL 3.1 API

  // Delete only if the context that created the name is still the live one; otherwise the name is already gone.
  if (const GLuint name = id(); name != 0) {
    assert(onWindowThread() && "GL object destroyed or reset off the Window's thread");
    switch (kind_) {
      case GlKind::kBuffer:
        glDeleteBuffers(1, &name);
        break;
      case GlKind::kVertexArray:
        glDeleteVertexArrays(1, &name);
        break;
      case GlKind::kFramebuffer:
        glDeleteFramebuffers(1, &name);
        break;
      case GlKind::kRenderbuffer:
        glDeleteRenderbuffers(1, &name);
        break;
      case GlKind::kTexture:
        glDeleteTextures(1, &name);
        break;
      case GlKind::kProgram:
        glDeleteProgram(name);
        break;
    }
  }
  id_ = 0;
  generation_ = 0;
}

}  // namespace detail

namespace {

using namespace gl31;  // NOLINT(google-build-using-namespace): glbinding's OpenGL 3.1 API

/// Returns the shader name, or the info log on failure.
std::expected<GLuint, std::string> compileShader(GLenum type, std::string_view source) {
  const GLuint shader = glCreateShader(type);
  const GLchar* text = source.data();
  const auto length = static_cast<GLint>(source.size());
  glShaderSource(shader, 1, &text, &length);
  glCompileShader(shader);
  GLint ok = 0;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
  if (ok != 0) return shader;
  GLint logLength = 0;
  glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &logLength);
  std::string log(static_cast<std::size_t>(std::max(logLength, 1)), '\0');
  GLsizei written = 0;
  glGetShaderInfoLog(shader, logLength, &written, log.data());
  log.resize(static_cast<std::size_t>(std::max(written, 0)));
  glDeleteShader(shader);
  return std::unexpected(std::move(log));
}

}  // namespace

std::expected<void, Error> Program::link(std::string_view vertexSource, std::string_view fragmentSource) {
  if (!name_.create()) return std::unexpected(Error{"Program::link: no Window (no GL context)"});

  const auto vertex = compileShader(GL_VERTEX_SHADER, vertexSource);
  if (!vertex) {
    name_.reset();
    return std::unexpected(Error{std::format("vertex shader: {}", vertex.error())});
  }
  const auto fragment = compileShader(GL_FRAGMENT_SHADER, fragmentSource);
  if (!fragment) {
    glDeleteShader(*vertex);
    name_.reset();
    return std::unexpected(Error{std::format("fragment shader: {}", fragment.error())});
  }

  const GLuint program = name_.id();
  glAttachShader(program, *vertex);
  glAttachShader(program, *fragment);
  glLinkProgram(program);
  glDetachShader(program, *vertex);
  glDetachShader(program, *fragment);
  glDeleteShader(*vertex);
  glDeleteShader(*fragment);

  GLint ok = 0;
  glGetProgramiv(program, GL_LINK_STATUS, &ok);
  if (ok != 0) return {};
  GLint logLength = 0;
  glGetProgramiv(program, GL_INFO_LOG_LENGTH, &logLength);
  std::string log(static_cast<std::size_t>(std::max(logLength, 1)), '\0');
  GLsizei written = 0;
  glGetProgramInfoLog(program, logLength, &written, log.data());
  log.resize(static_cast<std::size_t>(std::max(written, 0)));
  name_.reset();
  return std::unexpected(Error{std::format("program link: {}", log)});
}

int Program::attribLocation(const char* name) const { return empty() ? -1 : glGetAttribLocation(id(), name); }

int Program::uniformLocation(const char* name) const { return empty() ? -1 : glGetUniformLocation(id(), name); }

}  // namespace glviz
