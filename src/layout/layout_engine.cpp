#include "silenwm/core/layout_engine.hpp"
#include "silenwm/core/window.hpp"
#include "silenwm/core/workspace.hpp"
#include "silenwm/common/logging.hpp"
#include <algorithm>
#include <cmath>

namespace silenwm {

std::vector<Rect> LayoutEngine::calculate_layout(const Rect& area, const std::vector<Window*>& windows, Workspace* workspace) {
    if (windows.empty()) return {};

    // Separate tiled and floating windows
    std::vector<Window*> tiled_windows;
    std::vector<Window*> floating_windows;

    for (auto* window : windows) {
        if (window->floating()) {
            floating_windows.push_back(window);
        } else {
            tiled_windows.push_back(window);
        }
    }

    std::vector<Rect> result;
    result.reserve(windows.size());

    // Calculate tiled layout
    std::vector<Rect> tiled_rects;
    if (!tiled_windows.empty()) {
        Rect usable_area = apply_gaps(area, tiled_windows.size());

        switch (config_.mode) {
            case LayoutMode::MasterStack:
                tiled_rects = calculate_master_stack(usable_area, tiled_windows);
                break;
            case LayoutMode::MasterVertical:
                tiled_rects = calculate_master_vertical(usable_area, tiled_windows);
                break;
            case LayoutMode::Grid:
                tiled_rects = calculate_grid(usable_area, tiled_windows);
                break;
            case LayoutMode::Spiral:
                tiled_rects = calculate_spiral(usable_area, tiled_windows);
                break;
            case LayoutMode::Dwindle:
                tiled_rects = calculate_dwindle(usable_area, tiled_windows);
                break;
            case LayoutMode::Monocle:
                tiled_rects = calculate_monocle(usable_area, tiled_windows);
                break;
            case LayoutMode::Floating:
                // No tiling for floating mode
                break;
        }
    }

    // Apply border insets
    for (size_t i = 0; i < tiled_windows.size() && i < tiled_rects.size(); ++i) {
        Rect rect = tiled_rects[i];
        if (config_.border_width > 0 && !(config_.smart_borders && tiled_windows.size() == 1)) {
            rect = rect.inset(config_.border_width);
        }
        result.push_back(rect);
    }

    // Floating windows keep their geometry
    for (auto* window : floating_windows) {
        result.push_back(window->geometry());
    }

    return result;
}

Rect LayoutEngine::apply_gaps(const Rect& area, size_t window_count) const {
    if (window_count <= 1 && config_.smart_gaps) {
        return area;
    }

    uint32_t gap = config_.outer_gap;
    return Rect{
        area.x + static_cast<int32_t>(gap),
        area.y + static_cast<int32_t>(gap),
        area.width > gap * 2 ? area.width - gap * 2 : 0,
        area.height > gap * 2 ? area.height - gap * 2 : 0
    };
}

std::vector<Rect> LayoutEngine::calculate_master_stack(const Rect& area, const std::vector<Window*>& tiled_windows) {
    if (tiled_windows.empty()) return {};

    size_t count = tiled_windows.size();
    if (count == 1) {
        return {area};
    }

    float ratio = clamp(config_.master_ratio, 0.1f, 0.9f);
    uint32_t inner_gap = config_.inner_gap;

    bool horizontal = (config_.master_area == 0 || config_.master_area == 1);
    uint32_t master_size = horizontal ? area.width : area.height;
    uint32_t stack_size = horizontal ? area.height : area.width;

    uint32_t master_dim = static_cast<uint32_t>((master_size - inner_gap) * ratio);
    uint32_t stack_dim = master_size - master_dim - inner_gap;

    std::vector<Rect> rects;
    rects.reserve(count);

    // Master window
    if (horizontal) {
        Rect master_rect = {
            area.x + (config_.master_area == 1 ? static_cast<int32_t>(stack_dim + inner_gap) : 0),
            area.y,
            master_dim,
            stack_size
        };
        rects.push_back(master_rect);

        // Stack windows
        uint32_t stack_count = count - 1;
        uint32_t total_gaps = inner_gap * (stack_count > 0 ? stack_count - 1 : 0);
        uint32_t available = stack_dim > total_gaps ? stack_dim - total_gaps : 0;
        uint32_t base_height = stack_count > 0 ? available / stack_count : 0;
        uint32_t remainder = stack_count > 0 ? available % stack_count : 0;

        uint32_t current_pos = 0;
        for (size_t i = 0; i < stack_count; ++i) {
            uint32_t height = base_height + (i < remainder ? 1 : 0);
            Rect stack_rect = {
                area.x + (config_.master_area == 1 ? 0 : static_cast<int32_t>(master_dim + inner_gap)),
                static_cast<int32_t>(area.y + current_pos),
                stack_dim,
                height
            };
            rects.push_back(stack_rect);
            current_pos += height + inner_gap;
        }
    } else {
        Rect master_rect = {
            area.x,
            area.y + (config_.master_area == 3 ? static_cast<int32_t>(stack_dim + inner_gap) : 0),
            master_size,
            master_dim
        };
        rects.push_back(master_rect);

        // Stack windows
        uint32_t stack_count = count - 1;
        uint32_t total_gaps = inner_gap * (stack_count > 0 ? stack_count - 1 : 0);
        uint32_t available = stack_dim > total_gaps ? stack_dim - total_gaps : 0;
        uint32_t base_width = stack_count > 0 ? available / stack_count : 0;
        uint32_t remainder = stack_count > 0 ? available % stack_count : 0;

        uint32_t current_pos = 0;
        for (size_t i = 0; i < stack_count; ++i) {
            uint32_t width = base_width + (i < remainder ? 1 : 0);
            Rect stack_rect = {
                static_cast<int32_t>(area.x + current_pos),
                area.y + (config_.master_area == 3 ? 0 : static_cast<int32_t>(master_dim + inner_gap)),
                width,
                stack_dim
            };
            rects.push_back(stack_rect);
            current_pos += width + inner_gap;
        }
    }

    return rects;
}

std::vector<Rect> LayoutEngine::calculate_master_vertical(const Rect& area, const std::vector<Window*>& tiled_windows) {
    // Similar to master_stack but master on top/bottom
    // This is essentially the same as master_stack with master_area 2/3
    config_.master_area = 2;  // Top
    return calculate_master_stack(area, tiled_windows);
}

std::vector<Rect> LayoutEngine::calculate_grid(const Rect& area, const std::vector<Window*>& tiled_windows) {
    if (tiled_windows.empty()) return {};

    size_t count = tiled_windows.size();
    if (count == 1) return {area};

    // Calculate grid dimensions
    size_t cols = static_cast<size_t>(std::ceil(std::sqrt(count)));
    size_t rows = (count + cols - 1) / cols;

    uint32_t inner_gap = config_.inner_gap;
    uint32_t total_h_gaps = inner_gap * (cols > 0 ? cols - 1 : 0);
    uint32_t total_v_gaps = inner_gap * (rows > 0 ? rows - 1 : 0);

    uint32_t cell_width = area.width > total_h_gaps ? (area.width - total_h_gaps) / cols : 0;
    uint32_t cell_height = area.height > total_v_gaps ? (area.height - total_v_gaps) / rows : 0;

    std::vector<Rect> rects;
    rects.reserve(count);

    for (size_t i = 0; i < count; ++i) {
        size_t row = i / cols;
        size_t col = i % cols;

        uint32_t x = area.x + static_cast<int32_t>(col * (cell_width + inner_gap));
        uint32_t y = area.y + static_cast<int32_t>(row * (cell_height + inner_gap));

        // Last column/row gets remainder
        uint32_t w = cell_width;
        uint32_t h = cell_height;
        if (col == cols - 1) {
            w = area.width > total_h_gaps ? area.width - total_h_gaps - (cols - 1) * cell_width : 0;
        }
        if (row == rows - 1) {
            h = area.height > total_v_gaps ? area.height - total_v_gaps - (rows - 1) * cell_height : 0;
        }

        rects.push_back(Rect{static_cast<int32_t>(x), static_cast<int32_t>(y), w, h});
    }

    return rects;
}

std::vector<Rect> LayoutEngine::calculate_spiral(const Rect& area, const std::vector<Window*>& tiled_windows) {
    // Spiral layout: first window takes large portion, rest spiral around
    if (tiled_windows.empty()) return {};
    if (tiled_windows.size() == 1) return {area};

    std::vector<Rect> rects;
    rects.reserve(tiled_windows.size());

    Rect remaining = area;
    bool horizontal = true;
    bool forward = true;

    for (size_t i = 0; i < tiled_windows.size(); ++i) {
        float ratio = (i == 0) ? config_.master_ratio : 0.5f;
        ratio = clamp(ratio, 0.1f, 0.9f);

        if (horizontal) {
            uint32_t split = static_cast<uint32_t>((remaining.width - config_.inner_gap) * ratio);
            uint32_t other = remaining.width - split - config_.inner_gap;

            if (forward) {
                rects.push_back(Rect{remaining.x, remaining.y, split, remaining.height});
                remaining.x += static_cast<int32_t>(split + config_.inner_gap);
                remaining.width = other;
            } else {
                rects.push_back(Rect{remaining.x + static_cast<int32_t>(other + config_.inner_gap), remaining.y, split, remaining.height});
                remaining.width = other;
            }
        } else {
            uint32_t split = static_cast<uint32_t>((remaining.height - config_.inner_gap) * ratio);
            uint32_t other = remaining.height - split - config_.inner_gap;

            if (forward) {
                rects.push_back(Rect{remaining.x, remaining.y, remaining.width, split});
                remaining.y += static_cast<int32_t>(split + config_.inner_gap);
                remaining.height = other;
            } else {
                rects.push_back(Rect{remaining.x, remaining.y + static_cast<int32_t>(other + config_.inner_gap), remaining.width, split});
                remaining.height = other;
            }
        }

        horizontal = !horizontal;
        if (i > 0 && i % 2 == 0) {
            forward = !forward;
        }
    }

    return rects;
}

std::vector<Rect> LayoutEngine::calculate_dwindle(const Rect& area, const std::vector<Window*>& tiled_windows) {
    // Dwindle layout: similar to spiral but always splits the same direction
    if (tiled_windows.empty()) return {};
    if (tiled_windows.size() == 1) return {area};

    std::vector<Rect> rects;
    rects.reserve(tiled_windows.size());

    Rect remaining = area;
    bool horizontal = true;

    for (size_t i = 0; i < tiled_windows.size(); ++i) {
        float ratio = (i == 0) ? config_.master_ratio : 0.5f;
        ratio = clamp(ratio, 0.1f, 0.9f);

        if (horizontal) {
            uint32_t split = static_cast<uint32_t>((remaining.width - config_.inner_gap) * ratio);
            uint32_t other = remaining.width - split - config_.inner_gap;

            rects.push_back(Rect{remaining.x, remaining.y, split, remaining.height});
            remaining.x += static_cast<int32_t>(split + config_.inner_gap);
            remaining.width = other;
        } else {
            uint32_t split = static_cast<uint32_t>((remaining.height - config_.inner_gap) * ratio);
            uint32_t other = remaining.height - split - config_.inner_gap;

            rects.push_back(Rect{remaining.x, remaining.y, remaining.width, split});
            remaining.y += static_cast<int32_t>(split + config_.inner_gap);
            remaining.height = other;
        }

        horizontal = !horizontal;
    }

    return rects;
}

std::vector<Rect> LayoutEngine::calculate_monocle(const Rect& area, const std::vector<Window*>& tiled_windows) {
    if (tiled_windows.empty()) return {};

    std::vector<Rect> rects;
    rects.reserve(tiled_windows.size());

    for (size_t i = 0; i < tiled_windows.size(); ++i) {
        rects.push_back(area);
    }

    return rects;
}

void LayoutEngine::apply_layout(Workspace* workspace) {
    if (!workspace) return;

    // Get output geometry for workspace
    Output* output = workspace->output();
    if (!output) return;

    Rect area = output->geometry();
    auto windows = workspace->windows();
    auto rects = calculate_layout(area, windows, workspace);

    // Apply to tiled windows
    size_t tiled_idx = 0;
    for (auto* window : windows) {
        if (!window->floating() && tiled_idx < rects.size()) {
            window->set_pending_geometry(rects[tiled_idx]);
            tiled_idx++;
        }
    }

    // Apply pending geometries
    for (auto* window : windows) {
        window->apply_pending_geometry();
    }

    // Trigger layout callbacks
    // (would be implemented via events)
}

void LayoutEngine::add_window(Workspace* workspace, Window* window, bool master) {
    // Window added to workspace - layout will be recalculated
    apply_layout(workspace);
}

void LayoutEngine::remove_window(Workspace* workspace, Window* window) {
    // Window removed from workspace - layout will be recalculated
    apply_layout(workspace);
}

void LayoutEngine::move_window(Workspace* workspace, Window* window, int direction) {
    // Move window in layout (swap with neighbor)
    auto windows = workspace->tiled_windows();
    auto it = std::find(windows.begin(), windows.end(), window);
    if (it == windows.end()) return;

    size_t index = it - windows.begin();
    size_t target_index = index;

    // Calculate target based on direction and layout
    // This is simplified - real implementation would consider layout structure
    switch (direction) {
        case 0: // Left
            if (index > 0) target_index = index - 1;
            break;
        case 1: // Down
            target_index = std::min(index + 1, windows.size() - 1);
            break;
        case 2: // Up
            if (index > 0) target_index = index - 1;
            break;
        case 3: // Right
            target_index = std::min(index + 1, windows.size() - 1);
            break;
    }

    if (target_index != index) {
        std::swap(windows[index], windows[target_index]);
        apply_layout(workspace);
    }
}

void LayoutEngine::swap_windows(Workspace* workspace, Window* a, Window* b) {
    // Swap two windows in layout
    auto windows = workspace->tiled_windows();
    auto it_a = std::find(windows.begin(), windows.end(), a);
    auto it_b = std::find(windows.begin(), windows.end(), b);
    if (it_a != windows.end() && it_b != windows.end()) {
        std::iter_swap(it_a, it_b);
        apply_layout(workspace);
    }
}

void LayoutEngine::promote_to_master(Workspace* workspace, Window* window) {
    // Move window to master position
    auto windows = workspace->tiled_windows();
    auto it = std::find(windows.begin(), windows.end(), window);
    if (it != windows.begin()) {
        std::rotate(windows.begin(), it, it + 1);
        apply_layout(workspace);
    }
}

void LayoutEngine::demote_from_master(Workspace* workspace, Window* window) {
    // Move window from master to stack
    auto windows = workspace->tiled_windows();
    if (!windows.empty() && windows[0] == window && windows.size() > 1) {
        std::rotate(windows.begin(), windows.begin() + 1, windows.end());
        apply_layout(workspace);
    }
}

void LayoutEngine::set_master_ratio(float ratio) {
    config_.master_ratio = clamp(ratio, 0.1f, 0.9f);
}

void LayoutEngine::adjust_master_ratio(float delta) {
    config_.master_ratio = clamp(config_.master_ratio + delta, 0.1f, 0.9f);
}

void LayoutEngine::cycle_master_area() {
    config_.master_area = (config_.master_area + 1) % 4;
}

void LayoutEngine::set_outer_gap(uint32_t gap) {
    config_.outer_gap = std::min(gap, 256u);
}

void LayoutEngine::set_inner_gap(uint32_t gap) {
    config_.inner_gap = std::min(gap, 256u);
}

void LayoutEngine::adjust_outer_gap(int delta) {
    config_.outer_gap = clamp(config_.outer_gap + delta, 0, 256);
}

void LayoutEngine::adjust_inner_gap(int delta) {
    config_.inner_gap = clamp(config_.inner_gap + delta, 0, 256);
}

void LayoutEngine::set_layout_mode(LayoutMode mode) {
    config_.mode = mode;
}

void LayoutEngine::cycle_layout_mode() {
    int current = static_cast<int>(config_.mode);
    current = (current + 1) % static_cast<int>(LayoutMode::Floating);
    config_.mode = static_cast<LayoutMode>(current);
}

}  // namespace silenwm