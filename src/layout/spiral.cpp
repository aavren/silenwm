#include "silenwm/core/layout_engine.hpp"
#include "silenwm/core/window.hpp"
#include "silenwm/common/math.hpp"
#include <cmath>

namespace silenwm {

void LayoutEngine::layout_spiral(std::vector<Window*>& windows, const Rect& area, int gaps) {
    if (windows.empty()) return;

    Rect geom = area;
    geom.x += gaps;
    geom.y += gaps;
    geom.width -= 2 * gaps;
    geom.height -= 2 * gaps;

    if (geom.width <= 0 || geom.height <= 0) return;

    // Spiral layout: first window is largest, then spiral around
    size_t n = windows.size();

    if (n == 1) {
        windows[0]->set_geometry(geom);
        return;
    }

    // Main window takes most of the space
    Rect main_geom = geom;
    main_geom.width = geom.width * 2 / 3;
    main_geom.height = geom.height * 2 / 3;
    main_geom.x = geom.x + (geom.width - main_geom.width) / 2;
    main_geom.y = geom.y + (geom.height - main_geom.height) / 2;
    windows[0]->set_geometry(main_geom);

    // Remaining windows in a spiral around
    int cx = geom.x + geom.width / 2;
    int cy = geom.y + geom.height / 2;
    int radius = std::min(geom.width, geom.height) / 4;

    for (size_t i = 1; i < n; ++i) {
        double angle = 2 * M_PI * (i - 1) / (n - 1);
        int w = geom.width / 4;
        int h = geom.height / 4;

        Rect w_geom;
        w_geom.width = w;
        w_geom.height = h;
        w_geom.x = cx + static_cast<int>(radius * std::cos(angle)) - w / 2;
        w_geom.y = cy + static_cast<int>(radius * std::sin(angle)) - h / 2;

        // Keep within bounds
        w_geom.x = std::max(geom.x, std::min(w_geom.x, geom.x + geom.width - w));
        w_geom.y = std::max(geom.y, std::min(w_geom.y, geom.y + geom.height - h));

        windows[i]->set_geometry(w_geom);
    }
}

}  // namespace silenwm