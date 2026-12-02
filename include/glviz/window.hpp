#pragma once

#include <expected>
#include <memory>
#include <string>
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
  /// ImGui layout file (window positions, dock layout). Empty: the layout is not saved.
  std::string ini_file = "imgui.ini";
  /// Window names (as passed to ImGui::Begin) docked top to bottom with equal height.
  /// Used only when the ini file has no layout yet, so a layout the user changed is kept.
  std::vector<std::string> dock_rows;
};

/// One GLFW window with an OpenGL 3.1 context, glbinding and Dear ImGui (docking enabled) on top.
///
/// Only one Window may exist at a time: it owns glfwInit/glfwTerminate and the ImGui context.
/// Use it from one thread (the one that created it). Destroy every Texture before the Window.
///
///   auto window = glviz::Window::create({.title = "demo"});
///   while (window->begin_frame()) {
///     ImGui::Begin("image"); glviz::image(texture); ImGui::End();
///     window->end_frame();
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
  /// Returns false once the window should close; then do not call end_frame().
  [[nodiscard]] bool begin_frame();

  /// Renders the ImGui frame and swaps buffers.
  void end_frame();

  /// The next begin_frame() returns false.
  void request_close();

  /// GL_VERSION of the context, e.g. "4.6 (Compatibility Profile) Mesa 24.0".
  [[nodiscard]] std::string gl_version() const;

 private:
  struct Impl;
  explicit Window(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace glviz
