#pragma once

#include "silenwm/common/math.hpp"
#include <vector>
#include <string>
#include <memory>

namespace silenwm {

class Compositor;
class Window;
class Output;

class Workspace {
public:
    Workspace(Compositor* compositor, int index, Output* output = nullptr);
    ~Workspace();

    Workspace(const Workspace&) = delete;
    Workspace& operator=(const Workspace&) = delete;

    // Getters
    int index() const { return index_; }
    const std::string& name() const { return name_; }
    Output* output() const { return output_; }
    const std::vector<Window*>& windows() const { return windows_; }
    const std::vector<Window*>& tiled_windows() const { return tiled_windows_; }
    const std::vector<Window*>& floating_windows() const { return floating_windows_; }
    bool active() const { return active_; }

    // Window management
    void add_window(Window* window);
    void remove_window(Window* window);
    void reorder_window(Window* window, size_t new_index);

    // Layout
    void layout();
    void layout_tiled();
    void layout_floating();

    // Focus
    void focus_window(Window* window);
    Window* focused_window() const { return focused_window_; }
    Window* next_window(Window* current, bool wrap = true) const;
    Window* prev_window(Window* current, bool wrap = true) const;

    // State
    void set_active(bool active);
    void set_name(const std::string& name) { name_ = name; }
    void set_output(Output* output);

    // Events
    using WindowCallback = std::function<void(Window*)>;
    void on_window_added(WindowCallback cb) { window_added_callbacks_.push_back(std::move(cb)); }
    void on_window_removed(WindowCallback cb) { window_removed_callbacks_.push_back(std::move(cb)); }
    void on_focus_changed(WindowCallback cb) { focus_changed_callbacks_.push_back(std::move(cb)); }

    using LayoutCallback = std::function<void()>;
    void on_layout(LayoutCallback cb) { layout_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    int index_;
    std::string name_;
    Output* output_ = nullptr;

    std::vector<Window*> windows_;
    std::vector<Window*> tiled_windows_;
    std::vector<Window*> floating_windows_;
    Window* focused_window_ = nullptr;

    bool active_ = false;

    std::vector<WindowCallback> window_added_callbacks_;
    std::vector<WindowCallback> window_removed_callbacks_;
    std::vector<WindowCallback> focus_changed_callbacks_;
    std::vector<LayoutCallback> layout_callbacks_;
};

class WorkspaceManager {
public:
    WorkspaceManager(Compositor* compositor);
    ~WorkspaceManager();

    WorkspaceManager(const WorkspaceManager&) = delete;
    WorkspaceManager& operator=(const WorkspaceManager&) = delete;

    // Workspace creation/destruction
    Workspace* create_workspace(int index, Output* output = nullptr);
    void destroy_workspace(Workspace* workspace);
    Workspace* get_workspace(int index, Output* output = nullptr) const;
    Workspace* get_or_create_workspace(int index, Output* output = nullptr);

    // Workspace switching
    void focus_workspace(Workspace* workspace);
    void focus_workspace(int index, Output* output = nullptr);
    Workspace* current_workspace() const { return current_workspace_; }
    Workspace* current_workspace_for_output(Output* output) const;

    // Workspace navigation
    Workspace* next_workspace(Output* output = nullptr, bool wrap = true) const;
    Workspace* prev_workspace(Output* output = nullptr, bool wrap = true) const;

    // Window management across workspaces
    void move_window_to_workspace(Window* window, Workspace* target);
    void move_window_to_workspace(Window* window, int index, Output* output = nullptr);

    // Output association
    void assign_workspaces_to_output(Output* output, const std::vector<int>& indices);
    std::vector<Workspace*> workspaces_for_output(Output* output) const;

    // All workspaces
    const std::vector<std::unique_ptr<Workspace>>& all_workspaces() const { return workspaces_; }

    // Events
    using WorkspaceCallback = std::function<void(Workspace*)>;
    void on_workspace_created(WorkspaceCallback cb) { created_callbacks_.push_back(std::move(cb)); }
    void on_workspace_destroyed(WorkspaceCallback cb) { destroyed_callbacks_.push_back(std::move(cb)); }
    void on_workspace_focused(WorkspaceCallback cb) { focused_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    std::vector<std::unique_ptr<Workspace>> workspaces_;
    Workspace* current_workspace_ = nullptr;

    std::vector<WorkspaceCallback> created_callbacks_;
    std::vector<WorkspaceCallback> destroyed_callbacks_;
    std::vector<WorkspaceCallback> focused_callbacks_;

    // Configuration
    int workspace_count_ = 9;
    bool per_monitor_ = true;

    void apply_config(int count, bool per_monitor);
};

}  // namespace silenwm