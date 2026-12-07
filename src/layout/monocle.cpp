#include "silenwm/core/layout_engine.hpp"
#include "silenwm/core/window.hpp"
#include "silenwm/common/math.hpp"

namespace silenwm {

void LayoutEngine::layout_monocle(std::vector<Window*>& windows, const Rect& area, int gaps) {
    if (windows.empty()) return;

    Rect geom = area;
    geom.x += gaps;
    geom.y += gaps;
    geom.width -= 2 * gaps;
    geom.height -= 2 * gaps;

    if (geom.width <= 0 || geom.height <= 0) return;

    // Monocle: only show the first (focused) window fullscreen
    windows[0]->set_geometry(geom);

    // Hide other windows (set geometry to 0,0 or minimize)
    for (size_t i = 1; i < windows.size(); ++i) {
        windows[i]->set_geometry({0, 0, 0, 0});
    }
}

}  // namespace silenwm