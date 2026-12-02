#include "glviz/window.hpp"

// glbinding provides the GL declarations. GLFW_INCLUDE_NONE (set in CMake) keeps GLFW from including <GL/gl.h>.
#include <GLFW/glfw3.h>
#include <glbinding/gl31/gl.h>
#include <glbinding/glbinding.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <imgui_internal.h>  // DockBuilder* for the initial layout

#include <cstddef>
#include <expected>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace glviz {

namespace {

// OpenGL 3.1 pairs with GLSL 1.40 (used by ImGui's renderer shaders).
constexpr int kGlMajor = 3;
constexpr int kGlMinor = 1;
constexpr const char* kGlslVersion = "#version 140";
constexpr const char* kDockSpaceName = "glviz.dockspace";

std::unexpected<Error> glfw_error(const char* what) {
  const char* description = nullptr;
  const int code = glfwGetError(&description);
  return std::unexpected(
      Error{std::format("{}: {} (GLFW error {:#x})", what, description != nullptr ? description : "unknown", code)});
}

/// Splits the dock space into equal rows, top to bottom, and docks one window into each.
void build_row_layout(ImGuiID dockspace_id, const ImGuiViewport& viewport, const std::vector<std::string>& rows) {
  ImGui::DockBuilderRemoveNode(dockspace_id);
  ImGui::DockBuilderAddNode(dockspace_id, ImGuiDockNodeFlags_DockSpace);
  ImGui::DockBuilderSetNodeSize(dockspace_id, viewport.WorkSize);

  ImGuiID rest = dockspace_id;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    ImGuiID target = rest;
    if (i + 1 < rows.size()) {
      // The top part gets 1/(rows left), so all rows end up the same height.
      const float ratio = 1.0F / static_cast<float>(rows.size() - i);
      ImGui::DockBuilderSplitNode(rest, ImGuiDir_Up, ratio, &target, &rest);
    }
    ImGui::DockBuilderDockWindow(rows[i].c_str(), target);
  }
  ImGui::DockBuilderFinish(dockspace_id);
}

}  // namespace

struct Window::Impl {
  WindowOptions options;
  GLFWwindow* window = nullptr;
  bool glfw_ready = false;
  bool imgui_ready = false;
  bool imgui_glfw_ready = false;
  bool imgui_gl_ready = false;
  bool layout_checked = false;

  Impl() = default;
  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;
  Impl(Impl&&) = delete;
  Impl& operator=(Impl&&) = delete;

  // Tears down whatever create() got to, in reverse order.
  ~Impl() {
    if (imgui_gl_ready) ImGui_ImplOpenGL3_Shutdown();
    if (imgui_glfw_ready) ImGui_ImplGlfw_Shutdown();
    if (imgui_ready) ImGui::DestroyContext();
    if (window != nullptr) glfwDestroyWindow(window);
    if (glfw_ready) glfwTerminate();
  }
};

std::expected<Window, Error> Window::create(WindowOptions options) {
  auto impl = std::make_unique<Impl>();
  impl->options = std::move(options);
  const WindowOptions& opts = impl->options;

  if (glfwInit() != GLFW_TRUE) {
    return glfw_error("glfwInit failed");
  }
  impl->glfw_ready = true;

  // A 3.1 context has no core/compat profile split (that starts at 3.2), so no profile hint.
  // Drivers usually return a newer compatible context; gl_version() tells what we got.
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, kGlMajor);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, kGlMinor);
  impl->window = glfwCreateWindow(opts.width, opts.height, opts.title.c_str(), nullptr, nullptr);
  if (impl->window == nullptr) {
    return glfw_error("glfwCreateWindow failed (OpenGL 3.1 context)");
  }
  glfwMakeContextCurrent(impl->window);
  glfwSwapInterval(opts.vsync ? 1 : 0);
  glbinding::initialize(glfwGetProcAddress);

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  impl->imgui_ready = true;
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
  io.IniFilename = opts.ini_file.empty() ? nullptr : opts.ini_file.c_str();  // Impl is on the heap: pointer stays valid
  ImGui::StyleColorsDark();

  if (!ImGui_ImplGlfw_InitForOpenGL(impl->window, true)) {
    return std::unexpected(Error{"ImGui GLFW backend init failed"});
  }
  impl->imgui_glfw_ready = true;
  if (!ImGui_ImplOpenGL3_Init(kGlslVersion)) {
    return std::unexpected(Error{"ImGui OpenGL3 backend init failed"});
  }
  impl->imgui_gl_ready = true;

  return Window{std::move(impl)};
}

Window::Window(std::unique_ptr<Impl> impl) : impl_{std::move(impl)} {}
Window::Window(Window&&) noexcept = default;
Window& Window::operator=(Window&&) noexcept = default;
Window::~Window() = default;

bool Window::begin_frame() {
  glfwPollEvents();
  if (glfwWindowShouldClose(impl_->window) != 0) {
    return false;
  }
  ImGui_ImplOpenGL3_NewFrame();
  ImGui_ImplGlfw_NewFrame();
  ImGui::NewFrame();

  // The first NewFrame() loads the ini file, so only now do we know whether a saved layout exists.
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  const ImGuiID dockspace_id = ImGui::GetID(kDockSpaceName);
  if (!impl_->layout_checked) {
    impl_->layout_checked = true;
    if (!impl_->options.dock_rows.empty() && ImGui::DockBuilderGetNode(dockspace_id) == nullptr) {
      build_row_layout(dockspace_id, *viewport, impl_->options.dock_rows);
    }
  }
  ImGui::DockSpaceOverViewport(dockspace_id, viewport);
  return true;
}

void Window::end_frame() {
  using namespace gl31;  // NOLINT(google-build-using-namespace): glbinding's OpenGL 3.1 API

  ImGui::Render();
  int width = 0;
  int height = 0;
  glfwGetFramebufferSize(impl_->window, &width, &height);
  glViewport(0, 0, width, height);
  glClearColor(0.1F, 0.1F, 0.1F, 1.0F);
  glClear(GL_COLOR_BUFFER_BIT);
  ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
  glfwSwapBuffers(impl_->window);
}

void Window::request_close() { glfwSetWindowShouldClose(impl_->window, GLFW_TRUE); }

std::string Window::gl_version() const {
  const auto* version = gl31::glGetString(gl31::GL_VERSION);
  return version != nullptr ? std::string{reinterpret_cast<const char*>(version)} : std::string{"unknown"};
}

}  // namespace glviz
