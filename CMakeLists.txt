# glviz: small image/debug viewer on OpenGL 3.1 + glbinding + GLFW + Dear ImGui (docking branch, vendored).
#
# Dependencies: glfw3 and glbinding (find_package, e.g. from vcpkg: see vcpkg.json). Dear ImGui is in external/imgui.
# Consumers: find_package(glviz CONFIG REQUIRED) and link glviz::glviz. ImGui comes with it (glviz::imgui).
cmake_minimum_required(VERSION 3.24)
project(glviz
  VERSION 0.1.0
  DESCRIPTION "Image viewer on OpenGL 3.1, glbinding, GLFW and Dear ImGui (docking)"
  LANGUAGES CXX
)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(GLVIZ_WARNINGS_AS_ERRORS "Treat warnings in glviz's own sources as errors" OFF)

find_package(glfw3 CONFIG REQUIRED)
find_package(glbinding CONFIG REQUIRED)

# --- Dear ImGui v1.93.0-docking (external/imgui, MIT). Own target, built without glviz's warning flags. -------------
set(GLVIZ_IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/imgui")
add_library(glviz_imgui STATIC
  "${GLVIZ_IMGUI_DIR}/imgui.cpp"
  "${GLVIZ_IMGUI_DIR}/imgui_draw.cpp"
  "${GLVIZ_IMGUI_DIR}/imgui_tables.cpp"
  "${GLVIZ_IMGUI_DIR}/imgui_widgets.cpp"
  "${GLVIZ_IMGUI_DIR}/backends/imgui_impl_glfw.cpp"
  "${GLVIZ_IMGUI_DIR}/backends/imgui_impl_opengl3.cpp"
)
add_library(glviz::imgui ALIAS glviz_imgui)
set_target_properties(glviz_imgui PROPERTIES EXPORT_NAME imgui)
# SYSTEM: ImGui's headers must not trigger the consumers' (stricter) warnings.
target_include_directories(glviz_imgui SYSTEM PUBLIC
  "$<BUILD_INTERFACE:${GLVIZ_IMGUI_DIR}>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/glviz/imgui>"
)
target_include_directories(glviz_imgui PRIVATE "${GLVIZ_IMGUI_DIR}/backends")
# The OpenGL3 backend has its own small GL loader (dlopen on Linux); it does not clash with glbinding.
target_link_libraries(glviz_imgui PRIVATE glfw ${CMAKE_DL_LIBS})

# --- glviz ----------------------------------------------------------------------------------------------------------
add_library(glviz STATIC
  src/gl_objects.cpp
  src/image_widget.cpp
  src/scene_view.cpp
  src/texture.cpp
  src/window.cpp
)
add_library(glviz::glviz ALIAS glviz)
target_include_directories(glviz
  PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
  PRIVATE
    "${GLVIZ_IMGUI_DIR}/backends"
)
target_compile_features(glviz PUBLIC cxx_std_23)
set_target_properties(glviz PROPERTIES CXX_EXTENSIONS OFF COMPILE_WARNING_AS_ERROR ${GLVIZ_WARNINGS_AS_ERRORS})
# The public headers use ImGui types and callers draw their own ImGui widgets: ImGui is PUBLIC.
# GLFW and glbinding stay behind the API.
target_link_libraries(glviz
  PUBLIC glviz_imgui
  PRIVATE glfw glbinding::glbinding
)
# glbinding declares the GL API; GLFW must not include the system <GL/gl.h> as well.
target_compile_definitions(glviz PRIVATE GLFW_INCLUDE_NONE)
if(MSVC)  # cl and clang-cl
  target_compile_options(glviz PRIVATE /W4 /permissive-)
else()
  target_compile_options(glviz PRIVATE
    -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast -Wnull-dereference)
endif()

# --- Install: find_package(glviz) ----------------------------------------------------------------------------------
set(GLVIZ_CMAKE_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/glviz")

install(TARGETS glviz glviz_imgui EXPORT glvizTargets)
install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
# Under include/glviz/imgui so they never collide with another ImGui install.
install(FILES
  "${GLVIZ_IMGUI_DIR}/imgui.h"
  "${GLVIZ_IMGUI_DIR}/imconfig.h"
  "${GLVIZ_IMGUI_DIR}/imgui_internal.h"
  "${GLVIZ_IMGUI_DIR}/imstb_rectpack.h"
  "${GLVIZ_IMGUI_DIR}/imstb_textedit.h"
  "${GLVIZ_IMGUI_DIR}/imstb_truetype.h"
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/glviz/imgui"
)
install(EXPORT glvizTargets NAMESPACE glviz:: DESTINATION "${GLVIZ_CMAKE_DIR}")

configure_package_config_file(cmake/glvizConfig.cmake.in "${CMAKE_CURRENT_BINARY_DIR}/glvizConfig.cmake"
  INSTALL_DESTINATION "${GLVIZ_CMAKE_DIR}")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/glvizConfigVersion.cmake"
  COMPATIBILITY SameMinorVersion)
install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/glvizConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/glvizConfigVersion.cmake"
  DESTINATION "${GLVIZ_CMAKE_DIR}"
)
