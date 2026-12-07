#include "silenwm/core/layout_engine.hpp"
#include "silenwm/core/window.hpp"
#include "silenwm/common/math.hpp"

namespace silenwm {

void LayoutEngine::layout_floating(std::vector<Window*>& windows, const Rect& area, int gaps) {
    // Floating windows are positioned manually, just ensure they're within bounds
    for (auto* window : windows) {
        Rect geom = window->geometry();
        if (geom.width == 0 || geom.height == 0) {
            // Default size
            geom.width = area.width / 2;
            geom.height = area.height / 2;
            geom.x = area.x + (area.width - geom.width) / 2;
            geom.y = area.y + (area.height - geom.height) / 2;
        } else {
            // Clamp to area
            geom.x = std::max(area.x, std::min(geom.x, area.x + area.width - geom.width));
            geom.y = std::max(area.y, std::min(geom.y, area.y + area.height - geom.height));
        }
        window->set_geometry(geom);
    }
}

}  // namespace silenwm