#pragma once

#include "glviz/gl_objects.hpp"
#include "glviz/window.hpp"

#include <imgui.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace glviz {

/// 4x4 matrix, column-major (element (row, col) is m[col * 4 + row]), as OpenGL expects. Default: identity.
struct Mat4 {
  std::array<float, 16> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
};

/// A point, or one end of a line, with an RGBA8 colour.
struct ColorVertex {
  float x = 0.0F;
  float y = 0.0F;
  float z = 0.0F;
  std::uint8_t r = 255;
  std::uint8_t g = 255;
  std::uint8_t b = 255;
  std::uint8_t a = 255;
};

/// What to draw. The spans are only read during the call.
struct Scene {
  /// Points. They live in a persistent GPU buffer. With `pointsVersion == 0` they are uploaded every call. With a
  /// non-zero `pointsVersion` they are uploaded only when it differs from the version of the last upload; when it is
  /// the same, `points` is ignored (it may be empty) and the stored points are drawn. Change the version whenever the
  /// points change. (After the Window was replaced the stored points are gone: pass the points again with a new
  /// version.)
  std::span<const ColorVertex> points;
  std::uint64_t pointsVersion = 0;
  std::span<const ColorVertex> lines;  ///< Pairs of vertices: {0, 1}, {2, 3}, ... A trailing odd vertex is ignored.
  Mat4 view;                           ///< World to camera.
  Mat4 projection;                     ///< Camera to clip space.
  float pointSize = 3.0F;              ///< In pixels (glPointSize). Lines are 1 pixel wide.
  std::array<float, 4> background{0.08F, 0.08F, 0.1F, 1.0F};
};

struct PanelInfo {
  bool drawn = false;    ///< The scene was rendered and shown.
  bool hovered = false;  ///< The mouse is over the rendered image.
  bool active = false;   ///< A mouse button pressed on the image is still held (a drag may leave the image).
  ImVec2 size;           ///< Panel content size in ImGui units.
};

/// Offscreen size in pixels for a panel of availWidth x availHeight ImGui units on a display with the given
/// framebuffer scale. {0, 0} when the panel has no area. Pure math.
[[nodiscard]] WindowSize framebufferSize(float availWidth, float availHeight, float scaleX, float scaleY);

/// Renders a 3D scene of coloured points and lines into an offscreen framebuffer (colour texture plus depth
/// renderbuffer) and shows it in a dockable ImGui window.
/// Needs a live Window and its thread. A SceneView may outlive its Window (like Texture): it then renders nothing, and
/// rebuilds its GL objects if a new Window exists.
class SceneView {
 public:
  /// Renders into a `width` x `height` pixel target (resized when the size changed). Afterwards the default
  /// framebuffer is bound again and the viewport is restored. False if there is no Window or the size is invalid.
  [[nodiscard]] bool render(const Scene& scene, int width, int height);

  /// Dockable window `title` showing the scene at the panel's size times DisplayFramebufferScale, between
  /// beginFrame() and endFrame(). With `projectionForAspect` the projection is computed from the panel's width/height
  /// ratio (known only here) instead of `scene.projection`.
  PanelInfo draw(const char* title, const Scene& scene,
                 const std::function<Mat4(float aspect)>& projectionForAspect = {});

  /// Copies the last rendered image (RGBA8, rows bottom to top, as OpenGL stores it). False if nothing was rendered.
  [[nodiscard]] bool readPixels(std::vector<std::uint8_t>& rgba);

  [[nodiscard]] ImTextureID textureId() const;
  /// Number of point uploads so far (a cheap counter, for tests and statistics).
  [[nodiscard]] std::uint64_t uploadCount() const { return uploadCount_; }
  /// Capacity of the point buffer in vertices: grows by doubling, never shrinks.
  [[nodiscard]] std::size_t pointCapacity() const { return pointCapacity_; }
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }

 private:
  [[nodiscard]] bool ensureResources();
  [[nodiscard]] bool resizeTarget(int width, int height);
  void drawVertices(std::span<const ColorVertex> vertices, bool lines, Buffer& buffer, VertexArray& array);
  void uploadPoints(const Scene& scene);
  void drawPoints();

  Program program_;
  Buffer pointBuffer_;
  Buffer lineBuffer_;
  VertexArray pointArray_;
  VertexArray lineArray_;
  Framebuffer framebuffer_;
  Renderbuffer depth_;
  ColorTexture color_;
  std::size_t pointCapacity_ = 0;  // vertices the point buffer can hold
  std::size_t pointCount_ = 0;     // vertices stored
  std::uint64_t pointsUploadedVersion_ = 0;
  std::uint64_t uploadCount_ = 0;
  int viewLocation_ = -1;
  int projectionLocation_ = -1;
  int positionLocation_ = -1;
  int colorLocation_ = -1;
  int width_ = 0;
  int height_ = 0;
  int failedWidth_ = 0;  // last size whose framebuffer was incomplete (not retried until the size changes)
  int failedHeight_ = 0;
};

}  // namespace glviz
