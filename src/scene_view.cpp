#include "glviz/scene_view.hpp"

#include "window_thread.hpp"

#include <glbinding/gl31/gl.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <span>
#include <type_traits>
#include <vector>

namespace glviz {

namespace {

// GLSL 1.40 pairs with OpenGL 3.1. No gl_PointSize: the size comes from glPointSize
// (GL_PROGRAM_POINT_SIZE, the shader-controlled size, is not used).
constexpr const char* kVertexShader = R"(#version 140
uniform mat4 uView;
uniform mat4 uProjection;
in vec3 aPosition;
in vec4 aColor;
out vec4 vColor;
void main() {
  gl_Position = uProjection * uView * vec4(aPosition, 1.0);
  vColor = aColor;
}
)";

constexpr const char* kFragmentShader = R"(#version 140
in vec4 vColor;
out vec4 fragColor;
void main() {
  fragColor = vColor;
}
)";

constexpr std::size_t kColorOffset = 3 * sizeof(float);

static_assert(std::is_standard_layout_v<ColorVertex> && sizeof(ColorVertex) == kColorOffset + 4 &&
                  offsetof(ColorVertex, r) == kColorOffset,
              "ColorVertex is uploaded as is: 3 floats then 4 bytes");

}  // namespace

WindowSize framebufferSize(float availWidth, float availHeight, float scaleX, float scaleY) {
  if (!(availWidth > 0.0F) || !(availHeight > 0.0F) || !(scaleX > 0.0F) || !(scaleY > 0.0F)) return {};
  return {std::max(1, static_cast<int>(std::lround(availWidth * scaleX))),
          std::max(1, static_cast<int>(std::lround(availHeight * scaleY)))};
}

ImTextureID SceneView::textureId() const { return static_cast<ImTextureID>(color_.id()); }  // no GL calls

bool SceneView::ensureResources() {
  if (!program_.empty() && !framebuffer_.empty() && !depth_.empty() && !color_.empty()) return true;

  // First use, or the Window that owned the objects is gone (they are inert then): build everything again.
  width_ = 0;
  height_ = 0;
  pointCapacity_ = 0;
  pointCount_ = 0;
  pointsUploadedVersion_ = 0;
  if (const auto linked = program_.link(kVertexShader, kFragmentShader); !linked) {
    detail::logMessage(std::format("SceneView: {}", linked.error().message));
    return false;
  }
  if (!pointBuffer_.create() || !lineBuffer_.create() || !pointArray_.create() || !lineArray_.create() ||
      !framebuffer_.create() || !depth_.create() || !color_.create()) {
    program_.reset();
    return false;
  }
  viewLocation_ = program_.uniformLocation("uView");
  projectionLocation_ = program_.uniformLocation("uProjection");
  positionLocation_ = program_.attribLocation("aPosition");
  colorLocation_ = program_.attribLocation("aColor");
  return true;
}

bool SceneView::resizeTarget(int width, int height) {
  using namespace gl31;  // NOLINT(google-build-using-namespace): glbinding's OpenGL 3.1 API

  if (width == width_ && height == height_) return true;
  if (width == failedWidth_ && height == failedHeight_) return false;  // already reported: do not retry every frame
  width_ = 0;
  height_ = 0;

  glBindTexture(GL_TEXTURE_2D, color_.id());
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR));
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_LINEAR));
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, static_cast<GLint>(GL_CLAMP_TO_EDGE));
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, static_cast<GLint>(GL_CLAMP_TO_EDGE));
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  glBindTexture(GL_TEXTURE_2D, 0);

  glBindRenderbuffer(GL_RENDERBUFFER, depth_.id());
  glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
  glBindRenderbuffer(GL_RENDERBUFFER, 0);

  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_.id());
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_.id(), 0);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_.id());
  const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  if (!complete) {
    failedWidth_ = width;
    failedHeight_ = height;
    detail::logMessage(std::format("SceneView: framebuffer incomplete at {}x{}", width, height));
    return false;
  }

  failedWidth_ = 0;
  failedHeight_ = 0;
  width_ = width;
  height_ = height;
  return true;
}

namespace {

void setupAttributes(int positionLocation, int colorLocation) {
  using namespace gl31;  // NOLINT(google-build-using-namespace): glbinding's OpenGL 3.1 API

  const auto stride = static_cast<GLsizei>(sizeof(ColorVertex));
  if (positionLocation >= 0) {
    const auto location = static_cast<GLuint>(positionLocation);
    glEnableVertexAttribArray(location);
    glVertexAttribPointer(location, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
  }
  if (colorLocation >= 0) {
    const auto location = static_cast<GLuint>(colorLocation);
    glEnableVertexAttribArray(location);
    glVertexAttribPointer(location, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride,
                          reinterpret_cast<const void*>(kColorOffset));  // NOLINT(performance-no-int-to-ptr)
  }
}

}  // namespace

void SceneView::drawVertices(std::span<const ColorVertex> vertices, bool lines, Buffer& buffer, VertexArray& array) {
  using namespace gl31;  // NOLINT(google-build-using-namespace): glbinding's OpenGL 3.1 API

  const std::size_t count = lines ? vertices.size() & ~std::size_t{1} : vertices.size();
  if (count == 0) return;

  glBindVertexArray(array.id());
  glBindBuffer(GL_ARRAY_BUFFER, buffer.id());
  glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(count * sizeof(ColorVertex)), vertices.data(), GL_STREAM_DRAW);
  setupAttributes(positionLocation_, colorLocation_);
  glDrawArrays(lines ? GL_LINES : GL_POINTS, 0, static_cast<GLsizei>(count));
  glBindVertexArray(0);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void SceneView::uploadPoints(const Scene& scene) {
  using namespace gl31;  // NOLINT(google-build-using-namespace): glbinding's OpenGL 3.1 API

  if (scene.pointsVersion != 0 && scene.pointsVersion == pointsUploadedVersion_) return;  // unchanged: keep the buffer
  const std::size_t count = scene.points.size();
  pointsUploadedVersion_ = scene.pointsVersion;
  pointCount_ = count;
  if (count == 0) return;

  constexpr std::size_t kMinCapacity = 1024;
  if (count > pointCapacity_) {
    pointCapacity_ = std::max(kMinCapacity, pointCapacity_);
    while (pointCapacity_ < count) pointCapacity_ *= 2;
  }
  glBindBuffer(GL_ARRAY_BUFFER, pointBuffer_.id());
  // Orphan: a new, uninitialised store, so the driver need not wait for draws still reading the old one.
  glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(pointCapacity_ * sizeof(ColorVertex)), nullptr,
               GL_DYNAMIC_DRAW);
  glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(count * sizeof(ColorVertex)), scene.points.data());
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  ++uploadCount_;
}

void SceneView::drawPoints() {
  using namespace gl31;  // NOLINT(google-build-using-namespace): glbinding's OpenGL 3.1 API

  if (pointCount_ == 0) return;
  glBindVertexArray(pointArray_.id());
  glBindBuffer(GL_ARRAY_BUFFER, pointBuffer_.id());
  setupAttributes(positionLocation_, colorLocation_);
  glDrawArrays(GL_POINTS, 0, static_cast<GLsizei>(pointCount_));
  glBindVertexArray(0);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
}

bool SceneView::render(const Scene& scene, int width, int height) {
  using namespace gl31;  // NOLINT(google-build-using-namespace): glbinding's OpenGL 3.1 API

  if (width <= 0 || height <= 0) return false;
  if (detail::contextGeneration() == 0) return false;  // no Window: GL is not loaded
  assert(detail::onWindowThread() && "SceneView::render() called off the Window's thread");
  if (!ensureResources() || !resizeTarget(width, height)) return false;

  std::array<GLint, 4> viewport{};
  glGetIntegerv(GL_VIEWPORT, viewport.data());

  const GLboolean depthWasEnabled = glIsEnabled(GL_DEPTH_TEST);
  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_.id());
  glViewport(0, 0, width, height);
  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_BLEND);
  glDepthMask(GL_TRUE);
  glClearColor(scene.background[0], scene.background[1], scene.background[2], scene.background[3]);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  glEnable(GL_DEPTH_TEST);

  glUseProgram(program_.id());
  glUniformMatrix4fv(viewLocation_, 1, GL_FALSE, scene.view.m.data());
  glUniformMatrix4fv(projectionLocation_, 1, GL_FALSE, scene.projection.m.data());
  glLineWidth(1.0F);
  glPointSize(scene.pointSize);
  uploadPoints(scene);
  drawPoints();
  drawVertices(scene.lines, true, lineBuffer_, lineArray_);

  glUseProgram(0);
  if (depthWasEnabled == GL_FALSE) glDisable(GL_DEPTH_TEST);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
  return true;
}

bool SceneView::readPixels(std::vector<std::uint8_t>& rgba) {
  using namespace gl31;  // NOLINT(google-build-using-namespace): glbinding's OpenGL 3.1 API

  if (framebuffer_.empty()) {  // never rendered, or the Window is gone
    width_ = 0;
    height_ = 0;
  }
  if (width_ <= 0 || height_ <= 0) return false;
  assert(detail::onWindowThread() && "SceneView::readPixels() called off the Window's thread");
  rgba.resize(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_) * 4);
  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_.id());
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  glReadPixels(0, 0, width_, height_, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return true;
}

PanelInfo SceneView::draw(const char* title, const Scene& scene,
                          const std::function<Mat4(float)>& projectionForAspect) {
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{0.0F, 0.0F});
  const bool visible = ImGui::Begin(title, nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  ImGui::PopStyleVar();

  PanelInfo info;
  if (visible) {
    info.size = ImGui::GetContentRegionAvail();
    const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
    const WindowSize pixels = framebufferSize(info.size.x, info.size.y, scale.x, scale.y);
    if (pixels.width > 0) {
      Scene panelScene = scene;
      if (projectionForAspect) panelScene.projection = projectionForAspect(info.size.x / info.size.y);
      if (render(panelScene, pixels.width, pixels.height)) {
        // OpenGL's origin is bottom-left: flip v.
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImGui::Image(textureId(), info.size, ImVec2{0.0F, 1.0F}, ImVec2{1.0F, 0.0F});
        // An Image takes no input, so a drag on it would move the window: cover it with an invisible button.
        ImGui::SetCursorScreenPos(origin);
        ImGui::InvisibleButton(
            "##sceneInput", info.size,
            ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
        info.drawn = true;
        info.hovered = ImGui::IsItemHovered();
        info.active = ImGui::IsItemActive();
      }
    }
  }
  ImGui::End();
  return info;
}

}  // namespace glviz
