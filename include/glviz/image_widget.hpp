#pragma once

#include "glviz/texture.hpp"

#include <imgui.h>

#include <cstdint>
#include <vector>

namespace glviz {

/// ImU32 color in ImGui's packing (same as IM_COL32, without the macro's C casts).
constexpr ImU32 rgba(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a = 255) {
  return static_cast<ImU32>(r) | (static_cast<ImU32>(g) << 8U) | (static_cast<ImU32>(b) << 16U) |
         (static_cast<ImU32>(a) << 24U);
}

struct ImageOptions {
  /// Horizontal guide line every N image rows (0: none). After stereo rectification a scene point
  /// lies on the same row in both images, so it must sit on the same line in a left | right pair.
  int rowLineStep = 0;
  ImU32 rowLineColor = rgba(0, 255, 0, 160);
  /// Highlight the image row under the mouse and show the pixel (u, v) in a tooltip.
  bool hoverRow = true;
  ImU32 hoverRowColor = rgba(255, 220, 0);
};

/// Where an image goes inside a free region. Pure math, no ImGui or GL context needed.
struct ImageFit {
  float scale = 1.0F;  ///< Screen pixels per image pixel (at least 0.01).
  float width = 0.0F;  ///< Drawn size.
  float height = 0.0F;
  float offsetX = 0.0F;  ///< Shift from the region origin that centers the image (never negative).
  float offsetY = 0.0F;
};

struct PixelPos {
  int u = 0;
  int v = 0;
};

/// Fits an imageWidth x imageHeight image into availWidth x availHeight keeping the aspect ratio, centered.
[[nodiscard]] ImageFit fitImage(int imageWidth, int imageHeight, float availWidth, float availHeight);

/// Image rows that get a guide line: step, 2*step, ... below imageHeight. Empty when step <= 0.
[[nodiscard]] std::vector<int> rowGuideRows(int imageHeight, int step);

/// Screen y of the pixel centers of row v, for an image whose top edge is at screenTop.
[[nodiscard]] float rowToScreenY(float screenTop, int row, float scale);

/// Image pixel under the mouse, clamped to the image. (originX, originY) is the screen position of the top-left corner.
[[nodiscard]] PixelPos hoverPixel(float mouseX, float mouseY, float originX, float originY, float scale, int imageWidth,
                                  int imageHeight);

/// Image <-> screen mapping of a drawn image. Pure math. Pixel (u, v) covers [u, u + 1) x [v, v + 1) in image space.
struct ImageTransform {
  float originX = 0.0F;  ///< Screen position of the image's top-left corner.
  float originY = 0.0F;
  float scale = 1.0F;     ///< Screen pixels per image pixel.
  bool valid = false;     ///< True when an image was drawn. False (scale 0): skip overlays.
  bool hovered = false;   ///< The image is under the mouse (whatever `ImageOptions::hoverRow` says).
  PixelPos hoveredPixel;  ///< Valid when hovered.

  /// Screen position of the center of pixel (u, v); also accepts sub-pixel keypoint coordinates.
  [[nodiscard]] float toScreenX(float u) const { return originX + (u + 0.5F) * scale; }
  [[nodiscard]] float toScreenY(float v) const { return originY + (v + 0.5F) * scale; }
  /// Continuous image coordinates under a screen position (not clamped).
  [[nodiscard]] float toImageU(float x) const { return (x - originX) / scale - 0.5F; }
  [[nodiscard]] float toImageV(float y) const { return (y - originY) / scale - 0.5F; }
};

/// Draws the texture into the current ImGui window: scaled to fit the remaining space, aspect ratio kept, centered.
/// Returns the mapping so callers can draw overlays (keypoints, matches). Empty texture: nothing is drawn but a label,
/// `valid` is false and `scale` is 0.
ImageTransform image(const Texture& texture, const ImageOptions& options = {});

}  // namespace glviz
