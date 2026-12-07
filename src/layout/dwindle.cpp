#include "silenwm/core/layout_engine.hpp"
#include "silenwm/core/window.hpp"
#include "silenwm/common/math.hpp"

namespace silenwm {

void LayoutEngine::layout_dwindle(std::vector<Window*>& windows, const Rect& area, int gaps) {
    if (windows.empty()) return;

    Rect geom = area;
    geom.x += gaps;
    geom.y += gaps;
    geom.width -= 2 * gaps;
    geom.height -= 2 * gaps;

    if (geom.width <= 0 || geom.height <= 0) return;

    // Dwindle layout: recursively split the area
    std::function<void(std::vector<Window*>&, Rect, int)> layout_recursive =
        [&](std::vector<Window*>& ws, Rect r, int depth) {
            if (ws.empty()) return;
            if (ws.size() == 1) {
                ws[0]->set_geometry(r);
                return;
            }

            // Alternate between horizontal and vertical splits
            bool horizontal = depth % 2 == 0;

            if (horizontal) {
                // Split horizontally: first window on left, rest on right
                int w = r.width / 2;
                Rect first = r;
                first.width = w;
                ws[0]->set_geometry(first);

                Rect rest = r;
                rest.x += w + gaps;
                rest.width -= w + gaps;
                std::vector<Window*> rest_ws(ws.begin() + 1, ws.end());
                layout_recursive(rest_ws, rest, depth + 1);
            } else {
                // Split vertically: first window on top, rest on bottom
                int h = r.height / 2;
                Rect first = r;
                first.height = h;
                ws[0]->set_geometry(first);

                Rect rest = r;
                rest.y += h + gaps;
                rest.height -= h + gaps;
                std::vector<Window*> rest_ws(ws.begin() + 1, ws.end());
                layout_recursive(rest_ws, rest, depth + 1);
            }
        };

    layout_recursive(windows, geom, 0);
}

}  // namespace silenwm