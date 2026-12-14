#pragma once

#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace glviz {

struct Error {
  std::string message;
};

struct WindowOptions {
  std::string title = "glviz";
  int width = 1600;
  int height = 900;
  bool vsync = true;
  /// ImGui layout file (window positions, dock layout). Empty (default): the layout is not saved or loaded, so no
  /// file appears in the working directory.
  std::string iniFile;
  /// Window names (as passed to ImGui::Begin) docked top to bottom with equal height.
  /// Used only when the ini file has no layout yet, so a layout the user changed is kept.
  std::vector<std::string> dockRows;
  /// Receives GLFW errors after init and, in Debug builds (NDEBUG not defined), OpenGL errors from glviz and the
  /// application's glbinding calls. ImGui's own GL loader calls are not error-checked.
  /// Called on the thread that raised the error. Empty: messages go to stderr.
  std::function<void(std::string_view)> log;
};

struct WindowSize {
  int width = 0;
  int height = 0;
};

/// Caps a window of `width` x `height` to `fraction` of the work area (the monitor minus task bars). Used after
/// GLFW_SCALE_TO_MONITOR, which can make the default window bigger than the screen. Never grows the window; an unknown
/// work area (zero or negative size) leaves it unchanged.
[[nodiscard]] WindowSize capToWorkArea(WindowSize size, int workWidth, int workHeight, float fraction = 0.9F);

/// One GLFW window with an OpenGL 3.1 context, glbinding and Dear ImGui (docking enabled) on top.
///
/// Only one Window may exist at a time: it owns glfwInit/glfwTerminate and the ImGui context.
/// Use it from one thread (the one that created it). Destroy every Texture before the Window.
///
///   auto window = glviz::Window::create({.title = "demo"});
///   while (window->beginFrame()) {
///     ImGui::Begin("image"); glviz::image(texture); ImGui::End();
///     window->endFrame();
///   }
class Window {
 public:
  [[nodiscard]] static std::expected<Window, Error> create(WindowOptions options);

  Window(Window&&) noexcept;
  Window& operator=(Window&&) noexcept;
  Window(const Window&) = delete;
  Window& operator=(const Window&) = delete;
  ~Window();

  /// Polls events and starts an ImGui frame with a dock space over the whole window.
  /// With `waitForEvents` it sleeps until an event arrives or 100 ms pass instead of returning at once, so an idle
  /// loop does not spin.
  /// Returns false once the window should close; then do not call endFrame().
  [[nodiscard]] bool beginFrame(bool waitForEvents = false);

  /// Renders the ImGui frame and swaps buffers.
  void endFrame();

  /// The next beginFrame() rebuilds the `dockRows` layout, discarding the current (or saved) dock layout.
  void resetLayout();

  /// The next beginFrame() returns false.
  void requestClose();

  /// GL_VERSION of the context, e.g. "4.6 (Compatibility Profile) Mesa 24.0".
  [[nodiscard]] std::string glVersion() const;

 private:
  struct Impl;
  explicit Window(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace glviz
