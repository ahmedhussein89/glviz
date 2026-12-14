# glviz

Small image/debug viewer: OpenGL 3.1 (GLSL 1.40), [glbinding](https://github.com/cginternals/glbinding),
[GLFW](https://www.glfw.org) and [Dear ImGui](https://github.com/ocornut/imgui) (docking branch).
No OpenCV: images go in as `glviz::ImageView` (pointer, size, stride, pixel format).

## Dependencies

- glfw3 and glbinding: from vcpkg (`vcpkg.json`). On Linux the vcpkg glfw3 port needs X11 headers:
  `sudo apt install libxinerama-dev libxcursor-dev xorg-dev libglu1-mesa-dev pkg-config`.
- Dear ImGui v1.93.0-docking: vendored in `external/imgui` (core + GLFW and OpenGL3 backends, MIT, see its LICENSE.txt).
  To update: copy the same files from a newer `vX.Y.Z-docking` tag and fix the version in `CMakeLists.txt`.

## Build on its own

```
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake -DGLVIZ_WARNINGS_AS_ERRORS=ON
cmake --build build
```

## Use

```cmake
find_package(glviz CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE glviz::glviz)   # brings ImGui (<imgui.h>) along
```

```cpp
auto window = glviz::Window::create({.title = "demo", .dockRows = {"Image"}});
glviz::Texture texture;  // destroy textures before the window
texture.upload({.data = mat.data, .width = mat.cols, .height = mat.rows, .stride = mat.step});
while (window->beginFrame()) {
  if (ImGui::Begin("Image")) glviz::image(texture, {.rowLineStep = 20});
  ImGui::End();
  window->endFrame();
}
```

For 3D, `glviz::SceneView` renders coloured points and lines (`Scene`) offscreen and shows them in a dockable panel:
`sceneView.draw("Map", {.points = points, .lines = lines, .view = view, .projection = proj});` between `beginFrame()`
and `endFrame()`. `render()` and `readPixels()` give the same image without ImGui.

One `Window` at a time, used from the thread that created it.
