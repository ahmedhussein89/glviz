#include "glviz/window.hpp"

#include "window_thread.hpp"

// glbinding provides the GL declarations. GLFW_INCLUDE_NONE (set in CMake) keeps GLFW from including <GL/gl.h>.
#include <GLFW/glfw3.h>
#include <glbinding/AbstractFunction.h>
#include <glbinding/FunctionCall.h>
#include <glbinding/gl31/gl.h>
#include <glbinding/glbinding.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <imgui_internal.h>  // DockBuilder* for the initial layout

#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <expected>
#include <format>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace glviz {

namespace {

// One Window at a time: it owns glfwInit/glfwTerminate and the ImGui context.
std::atomic<bool> gWindowExists{false};
std::atomic<std::thread::id> gWindowThread{std::thread::id{}};
std::atomic<unsigned long long> gContextGeneration{0};  // 0 = no live GL context
std::atomic<unsigned long long> gNextGeneration{1};

// OpenGL 3.1 pairs with GLSL 1.40 (used by ImGui's renderer shaders).
constexpr int kGlMajor = 3;
constexpr int kGlMinor = 1;
constexpr const char* kGlslVersion = "#version 140";
constexpr double kIdleWaitSeconds = 0.1;
constexpr const char* kDockSpaceName = "glviz.dockspace";

// Set by create() for the lifetime of the (single) Window; used by the GLFW and GL error hooks.
std::function<void(std::string_view)> gLog;

void logMessage(std::string_view message) {
  if (gLog) {
    gLog(message);
  } else {
    std::fprintf(stderr, "glviz: %.*s\n", static_cast<int>(message.size()), message.data());
  }
}

void glfwErrorCallback(int code, const char* description) {
  logMessage(std::format("GLFW error {:#x}: {}", code, description != nullptr ? description : "unknown"));
}

#ifndef NDEBUG
const char* glErrorName(gl31::GLenum error) {
  switch (error) {
    case gl31::GL_INVALID_ENUM:
      return "GL_INVALID_ENUM";
    case gl31::GL_INVALID_VALUE:
      return "GL_INVALID_VALUE";
    case gl31::GL_INVALID_OPERATION:
      return "GL_INVALID_OPERATION";
    case gl31::GL_OUT_OF_MEMORY:
      return "GL_OUT_OF_MEMORY";
    case gl31::GL_INVALID_FRAMEBUFFER_OPERATION:
      return "GL_INVALID_FRAMEBUFFER_OPERATION";
    default:
      return "unknown GL error";
  }
}

// glGetError below is itself a callbacked call: the guard stops the recursion.
void glAfterCallback(const glbinding::FunctionCall& call) {
  thread_local bool inside = false;
  if (inside) return;
  inside = true;
  for (auto error = gl31::glGetError(); error != gl31::GL_NO_ERROR; error = gl31::glGetError()) {
    logMessage(std::format("OpenGL error {} after {}", glErrorName(error), call.function->name()));
  }
  inside = false;
}
#endif

std::unexpected<Error> glfwError(const char* what) {
  const char* description = nullptr;
  const int code = glfwGetError(&description);
  return std::unexpected(
      Error{std::format("{}: {} (GLFW error {:#x})", what, description != nullptr ? description : "unknown", code)});
}

/// Splits the dock space into equal rows, top to bottom, and docks one window into each.
void buildRowLayout(ImGuiID dockspaceId, const ImGuiViewport& viewport, const std::vector<std::string>& rows) {
  ImGui::DockBuilderRemoveNode(dockspaceId);
  ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
  ImGui::DockBuilderSetNodeSize(dockspaceId, viewport.WorkSize);

  ImGuiID rest = dockspaceId;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    ImGuiID target = rest;
    if (i + 1 < rows.size()) {
      // The top part gets 1/(rows left), so all rows end up the same height.
      const float ratio = 1.0F / static_cast<float>(rows.size() - i);
      ImGui::DockBuilderSplitNode(rest, ImGuiDir_Up, ratio, &target, &rest);
    }
    ImGui::DockBuilderDockWindow(rows[i].c_str(), target);
  }
  ImGui::DockBuilderFinish(dockspaceId);
}

}  // namespace

WindowSize capToWorkArea(WindowSize size, int workWidth, int workHeight, float fraction) {
  if (workWidth <= 0 || workHeight <= 0) return size;
  const int maxWidth = std::max(1, static_cast<int>(static_cast<float>(workWidth) * fraction));
  const int maxHeight = std::max(1, static_cast<int>(static_cast<float>(workHeight) * fraction));
  return {std::min(size.width, maxWidth), std::min(size.height, maxHeight)};
}

struct Window::Impl {
  WindowOptions options;
  GLFWwindow* window = nullptr;
  bool glfwReady = false;
  bool publishedContext = false;  // true while gContextGeneration holds this window's value
  bool imguiReady = false;
  bool imguiGlfwReady = false;
  bool imguiGlReady = false;
  bool layoutChecked = false;
  bool layoutResetRequested = false;
  bool afterCallbackSet = false;
  bool ownsSlot = false;  // true once create() claimed gWindowExists
  std::thread::id thread = std::this_thread::get_id();

  Impl() = default;
  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;
  Impl(Impl&&) = delete;
  Impl& operator=(Impl&&) = delete;

  // Tears down whatever create() got to, in reverse order.
  ~Impl() {
    // First: textures must see the context as gone before anything is torn down.
    if (publishedContext) gContextGeneration.store(0);
    // glbinding keys its function table by context handle; a new context can reuse the old handle value.
#ifndef NDEBUG
    if (afterCallbackSet) {
      glbinding::setCallbackMask(glbinding::CallbackMask::None);
      glbinding::setAfterCallback(nullptr);
    }
#endif
    if (publishedContext) glbinding::releaseCurrentContext();
    if (imguiGlReady) ImGui_ImplOpenGL3_Shutdown();
    if (imguiGlfwReady) ImGui_ImplGlfw_Shutdown();
    if (imguiReady) ImGui::DestroyContext();
    if (window != nullptr) glfwDestroyWindow(window);
    if (glfwReady) glfwTerminate();
    if (ownsSlot) {
      glfwSetErrorCallback(nullptr);
      gLog = nullptr;
      gWindowThread.store(std::thread::id{});
      gWindowExists.store(false);
    }
  }
};

std::expected<Window, Error> Window::create(WindowOptions options) {
  bool expected = false;
  if (!gWindowExists.compare_exchange_strong(expected, true)) {
    return std::unexpected(Error{"a glviz::Window already exists (only one is allowed)"});
  }
  auto impl = std::make_unique<Impl>();  // from here on ~Impl releases the slot
  impl->ownsSlot = true;
  gWindowThread.store(impl->thread);
  impl->options = std::move(options);
  const WindowOptions& opts = impl->options;

  gLog = opts.log;
  glfwSetErrorCallback(glfwErrorCallback);  // valid before glfwInit
  if (glfwInit() != GLFW_TRUE) {
    return glfwError("glfwInit failed");
  }
  impl->glfwReady = true;

  // A 3.1 context has no core/compat profile split (that starts at 3.2), so no profile hint.
  // Drivers usually return a newer compatible context; glVersion() tells what we got.
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, kGlMajor);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, kGlMinor);
  glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);  // size the window in proportion to the monitor's DPI scale
  impl->window = glfwCreateWindow(opts.width, opts.height, opts.title.c_str(), nullptr, nullptr);
  if (impl->window == nullptr) {
    return glfwError("glfwCreateWindow failed (OpenGL 3.1 context)");
  }
  // GLFW_SCALE_TO_MONITOR can make the window bigger than the screen (1600x900 at 150% is 2400x1350): cap it.
  if (GLFWmonitor* monitor = glfwGetPrimaryMonitor(); monitor != nullptr) {
    int workX = 0;
    int workY = 0;
    int workWidth = 0;
    int workHeight = 0;
    glfwGetMonitorWorkarea(monitor, &workX, &workY, &workWidth, &workHeight);
    WindowSize size;
    glfwGetWindowSize(impl->window, &size.width, &size.height);
    const WindowSize capped = capToWorkArea(size, workWidth, workHeight);
    if (capped.width != size.width || capped.height != size.height) {
      glfwSetWindowSize(impl->window, capped.width, capped.height);
    }
  }
  glfwMakeContextCurrent(impl->window);
  glfwSwapInterval(opts.vsync ? 1 : 0);
  glbinding::initialize(glfwGetProcAddress);
  gContextGeneration.store(gNextGeneration.fetch_add(1));
  impl->publishedContext = true;
#ifndef NDEBUG
  glbinding::setAfterCallback(glAfterCallback);
  glbinding::setCallbackMask(glbinding::CallbackMask::After);
  impl->afterCallbackSet = true;
#endif

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  impl->imguiReady = true;
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
  io.IniFilename = opts.iniFile.empty() ? nullptr : opts.iniFile.c_str();  // Impl is on the heap: pointer stays valid
  ImGui::StyleColorsDark();

  if (!ImGui_ImplGlfw_InitForOpenGL(impl->window, true)) {
    return std::unexpected(Error{"ImGui GLFW backend init failed"});
  }
  impl->imguiGlfwReady = true;
  // HiDPI: scale spacing and fonts by the window's content scale (1.0 on a 100% display). Set once at startup:
  // moving the window to a monitor with another scale is not tracked.
  const float dpiScale = ImGui_ImplGlfw_GetContentScaleForWindow(impl->window);
  if (dpiScale > 0.0F) {
    ImGui::GetStyle().ScaleAllSizes(dpiScale);
    ImGui::GetStyle().FontScaleDpi = dpiScale;
  }
  if (!ImGui_ImplOpenGL3_Init(kGlslVersion)) {
    return std::unexpected(Error{"ImGui OpenGL3 backend init failed"});
  }
  impl->imguiGlReady = true;

  return Window{std::move(impl)};
}

Window::Window(std::unique_ptr<Impl> impl) : impl_{std::move(impl)} {}
Window::Window(Window&&) noexcept = default;
Window& Window::operator=(Window&& other) noexcept {
  // Swap, so a live Window is never torn down (glfwTerminate) by the assignment itself.
  // The old state is destroyed with `other`.
  impl_.swap(other.impl_);
  return *this;
}
Window::~Window() = default;

bool Window::beginFrame(bool waitForEvents) {
  assert(impl_ != nullptr && "beginFrame() on a moved-from Window");
  assert(impl_->thread == std::this_thread::get_id() && "Window::beginFrame() called off the creating thread");
  if (impl_ == nullptr) return false;
  if (waitForEvents) {
    glfwWaitEventsTimeout(kIdleWaitSeconds);
  } else {
    glfwPollEvents();
  }
  if (glfwWindowShouldClose(impl_->window) != 0) {
    return false;
  }
  ImGui_ImplOpenGL3_NewFrame();
  ImGui_ImplGlfw_NewFrame();
  ImGui::NewFrame();

  // The first NewFrame() loads the ini file, so only now do we know whether a saved layout exists.
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  const ImGuiID dockspaceId = ImGui::GetID(kDockSpaceName);
  if (!impl_->layoutChecked) {
    impl_->layoutChecked = true;
    if (!impl_->options.dockRows.empty() && ImGui::DockBuilderGetNode(dockspaceId) == nullptr) {
      buildRowLayout(dockspaceId, *viewport, impl_->options.dockRows);
    }
  }
  if (impl_->layoutResetRequested) {
    impl_->layoutResetRequested = false;
    if (!impl_->options.dockRows.empty()) buildRowLayout(dockspaceId, *viewport, impl_->options.dockRows);
  }
  ImGui::DockSpaceOverViewport(dockspaceId, viewport);
  return true;
}

void Window::endFrame() {
  assert(impl_ != nullptr && "endFrame() on a moved-from Window");
  assert(impl_->thread == std::this_thread::get_id() && "Window::endFrame() called off the creating thread");
  if (impl_ == nullptr) return;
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

void Window::resetLayout() {
  assert(impl_ != nullptr && "resetLayout() on a moved-from Window");
  assert(impl_->thread == std::this_thread::get_id() && "Window::resetLayout() called off the creating thread");
  if (impl_ == nullptr) return;
  impl_->layoutResetRequested = true;
}

void Window::requestClose() {
  assert(impl_ != nullptr && "requestClose() on a moved-from Window");
  assert(impl_->thread == std::this_thread::get_id() && "Window::requestClose() called off the creating thread");
  if (impl_ == nullptr) return;
  glfwSetWindowShouldClose(impl_->window, GLFW_TRUE);
}

namespace detail {

bool onWindowThread() noexcept {
  const std::thread::id owner = gWindowThread.load();
  return owner == std::thread::id{} || owner == std::this_thread::get_id();
}

}  // namespace detail

unsigned long long detail::contextGeneration() noexcept { return gContextGeneration.load(); }

void detail::logMessage(std::string_view message) { ::glviz::logMessage(message); }

std::string Window::glVersion() const {
  if (impl_ == nullptr) return "unknown";
  const auto* version = gl31::glGetString(gl31::GL_VERSION);
  return version != nullptr ? std::string{reinterpret_cast<const char*>(version)} : std::string{"unknown"};
}

}  // namespace glviz
