#pragma once

#include "glviz/texture.hpp"

#include <imgui.h>

#include <cstdint>

namespace glviz {

/// ImU32 color in ImGui's packing (same as IM_COL32, without the macro's C casts).
constexpr ImU32 rgba(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a = 255) {
  return static_cast<ImU32>(r) | (static_cast<ImU32>(g) << 8U) | (static_cast<ImU32>(b) << 16U) |
         (static_cast<ImU32>(a) << 24U);
}

struct ImageOptions {
  /// Horizontal guide line every N image rows (0: none). After stereo rectification a scene point
  /// lies on the same row in both images, so it must sit on the same line in a left | right pair.
  int row_line_step = 0;
  ImU32 row_line_color = rgba(0, 255, 0, 160);
  /// Highlight the image row under the mouse and show the pixel (u, v) in a tooltip.
  bool hover_row = true;
  ImU32 hover_row_color = rgba(255, 220, 0);
};

/// Draws the texture into the current ImGui window: scaled to fit the remaining space, aspect ratio kept, centered.
void image(const Texture& texture, const ImageOptions& options = {});

}  // namespace glviz
