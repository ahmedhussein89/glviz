#include "glviz/image_widget.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace glviz {

ImageFit fitImage(int imageWidth, int imageHeight, float availWidth, float availHeight) {
  const auto width = static_cast<float>(imageWidth);
  const auto height = static_cast<float>(imageHeight);
  ImageFit fit;
  fit.scale = std::max(std::min(availWidth / width, availHeight / height), 0.01F);
  fit.width = width * fit.scale;
  fit.height = height * fit.scale;
  fit.offsetX = std::max(0.0F, (availWidth - fit.width) * 0.5F);
  fit.offsetY = std::max(0.0F, (availHeight - fit.height) * 0.5F);
  return fit;
}

std::vector<int> rowGuideRows(int imageHeight, int step) {
  std::vector<int> rows;
  if (step <= 0) return rows;
  for (int v = step; v < imageHeight; v += step) rows.push_back(v);
  return rows;
}

float rowToScreenY(float screenTop, int row, float scale) {
  return screenTop + (static_cast<float>(row) + 0.5F) * scale;
}

PixelPos hoverPixel(float mouseX, float mouseY, float originX, float originY, float scale, int imageWidth,
                    int imageHeight) {
  return {std::clamp(static_cast<int>(std::floor((mouseX - originX) / scale)), 0, imageWidth - 1),
          std::clamp(static_cast<int>(std::floor((mouseY - originY) / scale)), 0, imageHeight - 1)};
}

ImageTransform image(const Texture& texture, const ImageOptions& options) {
  if (texture.empty()) {
    ImGui::TextUnformatted("(no image)");
    ImageTransform none;
    none.scale = 0.0F;
    return none;
  }
  // Fit into the free space of the window, keep the aspect ratio, center.
  const ImVec2 avail = ImGui::GetContentRegionAvail();
  const ImageFit fit = fitImage(texture.width(), texture.height(), avail.x, avail.y);
  const float scale = fit.scale;
  const ImVec2 size{fit.width, fit.height};
  const ImVec2 cursor = ImGui::GetCursorPos();
  ImGui::SetCursorPos(ImVec2{cursor.x + fit.offsetX, cursor.y + fit.offsetY});

  ImGui::Image(texture.id(), size);
  const ImVec2 p0 = ImGui::GetItemRectMin();
  const ImVec2 p1 = ImGui::GetItemRectMax();
  ImDrawList* draw = ImGui::GetWindowDrawList();
  ImageTransform transform;
  transform.originX = p0.x;
  transform.originY = p0.y;
  transform.scale = scale;
  transform.valid = true;

  // Lines go through the pixel centers of row v, the same rows cv::line(…, {0, v}, …) would paint.
  for (const int v : rowGuideRows(texture.height(), options.rowLineStep)) {
    const float y = rowToScreenY(p0.y, v, scale);
    draw->AddLine(ImVec2{p0.x, y}, ImVec2{p1.x, y}, options.rowLineColor);
  }

  if (ImGui::IsItemHovered()) {
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const PixelPos px = hoverPixel(mouse.x, mouse.y, p0.x, p0.y, scale, texture.width(), texture.height());
    transform.hovered = true;
    transform.hoveredPixel = px;
    if (options.hoverRow) {
      const float y = rowToScreenY(p0.y, px.v, scale);
      draw->AddLine(ImVec2{p0.x, y}, ImVec2{p1.x, y}, options.hoverRowColor);
      ImGui::SetTooltip("u=%d v=%d", px.u, px.v);
    }
  }
  return transform;
}

}  // namespace glviz
