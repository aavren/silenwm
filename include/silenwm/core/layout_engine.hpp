#pragma once

#include "silenwm/common/math.hpp"
#include "silenwm/core/workspace.hpp"
#include <vector>
#include <memory>

namespace silenwm {

class Window;
class Workspace;
class Output;

enum class LayoutMode {
    MasterStack,    // Master on left/right, stack on other side
    MasterVertical, // Master on top/bottom, stack on other side
    Grid,           // Grid layout
    Spiral,         // Spiral layout
    Dwindle,        // Dwindle layout
    Monocle,        // Fullscreen single window
    Floating,       // Floating (manual positioning)
};

struct LayoutConfig {
    LayoutMode mode = LayoutMode::MasterStack;
    float master_ratio = 0.60f;
    uint32_t outer_gap = 8;
    uint32_t inner_gap = 6;
    uint32_t border_width = 2;
    bool smart_gaps = true;       // No gaps when only one window
    bool smart_borders = true;    // No borders when only one window
    int master_area = 0;          // 0=left, 1=right, 2=top, 3=bottom
};

class LayoutEngine {
public:
    LayoutEngine();
    ~LayoutEngine() = default;

    // Configuration
    void set_config(const LayoutConfig& config) { config_ = config; }
    const LayoutConfig& config() const { return config_; }
    LayoutConfig& config() { return config_; }

    // Layout calculation
    std::vector<Rect> calculate_layout(const Rect& area, const std::vector<Window*>& windows, Workspace* workspace);
    std::vector<Rect> calculate_master_stack(const Rect& area, const std::vector<Window*>& tiled_windows);
    std::vector<Rect> calculate_master_vertical(const Rect& area, const std::vector<Window*>& tiled_windows);
    std::vector<Rect> calculate_grid(const Rect& area, const std::vector<Window*>& tiled_windows);
    std::vector<Rect> calculate_spiral(const Rect& area, const std::vector<Window*>& tiled_windows);
    std::vector<Rect> calculate_dwindle(const Rect& area, const std::vector<Window*>& tiled_windows);
    std::vector<Rect> calculate_monocle(const Rect& area, const std::vector<Window*>& tiled_windows);

    // Apply layout to workspace
    void apply_layout(Workspace* workspace);

    // Window operations
    void add_window(Workspace* workspace, Window* window, bool master = false);
    void remove_window(Workspace* workspace, Window* window);
    void move_window(Workspace* workspace, Window* window, int direction);  // 0=left, 1=down, 2=up, 3=right
    void swap_windows(Workspace* workspace, Window* a, Window* b);
    void promote_to_master(Workspace* workspace, Window* window);
    void demote_from_master(Workspace* workspace, Window* window);

    // Master area manipulation
    void set_master_ratio(float ratio);
    void adjust_master_ratio(float delta);
    void cycle_master_area();

    // Gap manipulation
    void set_outer_gap(uint32_t gap);
    void set_inner_gap(uint32_t gap);
    void adjust_outer_gap(int delta);
    void adjust_inner_gap(int delta);

    // Layout mode
    void set_layout_mode(LayoutMode mode);
    void cycle_layout_mode();

private:
    LayoutConfig config_;

    // Helper functions
    Rect apply_gaps(const Rect& area, size_t window_count) const;
    std::vector<Rect> split_area(const Rect& area, size_t count, float ratio, bool horizontal) const;
    Rect calculate_window_rect(const Rect& area, const Window* window, const std::vector<Rect>& layout_rects, size_t index) const;
};

}  // namespace silenwm