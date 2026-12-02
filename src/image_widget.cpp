#include "glviz/image_widget.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace glviz {

void image(const Texture& texture, const ImageOptions& options) {
  if (texture.empty()) {
    ImGui::TextUnformatted("(no image)");
    return;
  }
  const auto width = static_cast<float>(texture.width());
  const auto height = static_cast<float>(texture.height());

  // Fit into the free space of the window, keep the aspect ratio, center.
  const ImVec2 avail = ImGui::GetContentRegionAvail();
  const float scale = std::max(std::min(avail.x / width, avail.y / height), 0.01F);
  const ImVec2 size{width * scale, height * scale};
  const ImVec2 cursor = ImGui::GetCursorPos();
  ImGui::SetCursorPos(ImVec2{cursor.x + std::max(0.0F, (avail.x - size.x) * 0.5F),
                             cursor.y + std::max(0.0F, (avail.y - size.y) * 0.5F)});

  ImGui::Image(texture.id(), size);
  const ImVec2 p0 = ImGui::GetItemRectMin();
  const ImVec2 p1 = ImGui::GetItemRectMax();
  ImDrawList* draw = ImGui::GetWindowDrawList();

  // Lines go through the pixel centers of row v, the same rows cv::line(…, {0, v}, …) would paint.
  const auto row_to_screen = [&](int v) { return p0.y + (static_cast<float>(v) + 0.5F) * scale; };

  if (options.row_line_step > 0) {
    for (int v = options.row_line_step; v < texture.height(); v += options.row_line_step) {
      const float y = row_to_screen(v);
      draw->AddLine(ImVec2{p0.x, y}, ImVec2{p1.x, y}, options.row_line_color);
    }
  }

  if (options.hover_row && ImGui::IsItemHovered()) {
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const int u = std::clamp(static_cast<int>(std::floor((mouse.x - p0.x) / scale)), 0, texture.width() - 1);
    const int v = std::clamp(static_cast<int>(std::floor((mouse.y - p0.y) / scale)), 0, texture.height() - 1);
    const float y = row_to_screen(v);
    draw->AddLine(ImVec2{p0.x, y}, ImVec2{p1.x, y}, options.hover_row_color);
    ImGui::SetTooltip("u=%d v=%d", u, v);
  }
}

}  // namespace glviz
