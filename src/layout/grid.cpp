#include "silenwm/core/layout_engine.hpp"
#include "silenwm/core/window.hpp"
#include "silenwm/common/math.hpp"
#include <cmath>

namespace silenwm {

void LayoutEngine::layout_grid(std::vector<Window*>& windows, const Rect& area, int gaps) {
    if (windows.empty()) return;

    Rect geom = area;
    geom.x += gaps;
    geom.y += gaps;
    geom.width -= 2 * gaps;
    geom.height -= 2 * gaps;

    if (geom.width <= 0 || geom.height <= 0) return;

    size_t n = windows.size();
    size_t cols = static_cast<size_t>(std::ceil(std::sqrt(n)));
    size_t rows = (n + cols - 1) / cols;

    int cell_width = (geom.width - (cols - 1) * gaps) / static_cast<int>(cols);
    int cell_height = (geom.height - (rows - 1) * gaps) / static_cast<int>(rows);

    for (size_t i = 0; i < n; ++i) {
        size_t row = i / cols;
        size_t col = i % cols;

        Rect w_geom;
        w_geom.x = geom.x + col * (cell_width + gaps);
        w_geom.y = geom.y + row * (cell_height + gaps);
        w_geom.width = cell_width;
        w_geom.height = cell_height;

        windows[i]->set_geometry(w_geom);
    }
}

}  // namespace silenwm