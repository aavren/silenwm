#include "silenwm/core/layout_engine.hpp"
#include "silenwm/core/window.hpp"
#include "silenwm/common/math.hpp"
#include <algorithm>

namespace silenwm {

void LayoutEngine::layout_master_stack(std::vector<Window*>& windows, const Rect& area, int gaps) {
    if (windows.empty()) return;

    Rect geom = area;
    geom.x += gaps;
    geom.y += gaps;
    geom.width -= 2 * gaps;
    geom.height -= 2 * gaps;

    if (geom.width <= 0 || geom.height <= 0) return;

    Window* master = windows[0];
    size_t stack_count = windows.size() - 1;

    if (stack_count == 0) {
        // Only master window
        master->set_geometry(geom);
        return;
    }

    // Master takes left portion (or top portion for horizontal layout)
    int master_width = static_cast<int>(geom.width * master_stack_ratio_);
    if (master_width < 100) master_width = 100;
    if (master_width > geom.width - 100) master_width = geom.width - 100;

    // Master area
    Rect master_geom = geom;
    master_geom.width = master_width;
    master->set_geometry(master_geom);

    // Stack area
    Rect stack_geom = geom;
    stack_geom.x += master_width + gaps;
    stack_geom.width -= master_width + gaps;

    // Layout stack windows vertically
    int stack_height = stack_geom.height / static_cast<int>(stack_count);
    if (stack_height < 50) stack_height = 50;

    for (size_t i = 1; i < windows.size(); ++i) {
        Rect w_geom = stack_geom;
        w_geom.y += (i - 1) * (stack_height + gaps);
        w_geom.height = stack_height;
        windows[i]->set_geometry(w_geom);
    }
}

}  // namespace silenwm