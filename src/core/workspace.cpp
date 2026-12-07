#include "silenwm/core/workspace.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/core/window.hpp"
#include "silenwm/core/output.hpp"
#include "silenwm/core/layout_engine.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

Workspace::Workspace(Compositor* compositor, int index, Output* output)
    : compositor_(compositor)
    , index_(index)
    , name_(std::to_string(index + 1))
    , output_(output)
    , active_(false) {
    LOG_INFO("Created workspace {} on output {}", index_, output_ ? output_->name() : "none");
}

Workspace::~Workspace() = default;

void Workspace::add_window(Window* window) {
    windows_.push_back(window);
    if (window->floating()) {
        floating_windows_.push_back(window);
    } else {
        tiled_windows_.push_back(window);
    }

    // Notify callbacks
    for (auto& cb : window_added_callbacks_) {
        cb(window);
    }

    // Trigger layout
    layout();
}

void Workspace::remove_window(Window* window) {
    auto it = std::find(windows_.begin(), windows_.end(), window);
    if (it != windows_.end()) {
        windows_.erase(it);
    }

    it = std::find(tiled_windows_.begin(), tiled_windows_.end(), window);
    if (it != tiled_windows_.end()) {
        tiled_windows_.erase(it);
    }

    it = std::find(floating_windows_.begin(), floating_windows_.end(), window);
    if (it != floating_windows_.end()) {
        floating_windows_.erase(it);
    }

    if (focused_window_ == window) {
        focused_window_ = windows_.empty() ? nullptr : windows_.back();
    }

    // Notify callbacks
    for (auto& cb : window_removed_callbacks_) {
        cb(window);
    }

    // Trigger layout
    layout();
}

void Workspace::reorder_window(Window* window, size_t new_index) {
    auto it = std::find(windows_.begin(), windows_.end(), window);
    if (it != windows_.end() && new_index < windows_.size()) {
        windows_.erase(it);
        windows_.insert(windows_.begin() + new_index, window);
        layout();
    }
}

void Workspace::layout() {
    layout_tiled();
    layout_floating();

    // Notify callbacks
    for (auto& cb : layout_callbacks_) {
        cb();
    }
}

void Workspace::layout_tiled() {
    if (tiled_windows_.empty() || !output_) return;

    Rect output_geom = output_->geometry();
    int gaps = compositor_->config().window.gaps;

    // Use layout engine
    compositor_->layout_engine().layout_tiled(tiled_windows_, output_geom, gaps);
}

void Workspace::layout_floating() {
    for (auto* window : floating_windows_) {
        if (window->geometry().width == 0 || window->geometry().height == 0) {
            // Center on output
            if (output_) {
                Rect out_geom = output_->geometry();
                int x = out_geom.x + (out_geom.width - window->geometry_.width) / 2;
                int y = out_geom.y + (out_geom.height - window->geometry_.height) / 2;
                window->set_geometry({x, y, window->geometry_.width, window->geometry_.height});
            }
        }
    }
}

void Workspace::focus_window(Window* window) {
    if (window && std::find(windows_.begin(), windows_.end(), window) == windows_.end()) {
        return;
    }

    Window* old_focus = focused_window_;
    focused_window_ = window;

    if (window) {
        window->activate(true);
    }
    if (old_focus && old_focus != window) {
        old_focus->activate(false);
    }

    // Notify callbacks
    for (auto& cb : focus_changed_callbacks_) {
        cb(window);
    }
}

Window* Workspace::next_window(Window* current, bool wrap) const {
    auto it = std::find(windows_.begin(), windows_.end(), current);
    if (it == windows_.end()) {
        return windows_.empty() ? nullptr : windows_.front();
    }
    ++it;
    if (it == windows_.end()) {
        return wrap ? windows_.front() : nullptr;
    }
    return *it;
}

Window* Workspace::prev_window(Window* current, bool wrap) const {
    auto it = std::find(windows_.begin(), windows_.end(), current);
    if (it == windows_.end()) {
        return windows_.empty() ? nullptr : windows_.back();
    }
    if (it == windows_.begin()) {
        return wrap ? windows_.back() : nullptr;
    }
    --it;
    return *it;
}

void Workspace::set_active(bool active) {
    active_ = active;
    if (active) {
        if (focused_window_) {
            focused_window_->activate(true);
        }
    } else {
        if (focused_window_) {
            focused_window_->activate(false);
        }
    }
}

void Workspace::set_output(Output* output) {
    output_ = output;
    layout();
}

// WorkspaceManager implementation
WorkspaceManager::WorkspaceManager(Compositor* compositor)
    : compositor_(compositor)
    , workspace_count_(compositor->config().workspace.count)
    , per_monitor_(compositor->config().workspace.per_monitor) {
    apply_config(workspace_count_, per_monitor_);
}

WorkspaceManager::~WorkspaceManager() = default;

Workspace* WorkspaceManager::create_workspace(int index, Output* output) {
    auto workspace = std::make_unique<Workspace>(compositor_, index, output);
    Workspace* ptr = workspace.get();
    workspaces_.push_back(std::move(workspace));

    for (auto& cb : created_callbacks_) {
        cb(ptr);
    }

    return ptr;
}

void WorkspaceManager::destroy_workspace(Workspace* workspace) {
    auto it = std::find_if(workspaces_.begin(), workspaces_.end(),
        [workspace](const std::unique_ptr<Workspace>& w) { return w.get() == workspace; });
    if (it != workspaces_.end()) {
        for (auto& cb : destroyed_callbacks_) {
            cb(workspace);
        }
        workspaces_.erase(it);
    }
}

Workspace* WorkspaceManager::get_workspace(int index, Output* output) const {
    for (auto& ws : workspaces_) {
        if (ws->index() == index && ws->output() == output) {
            return ws.get();
        }
    }
    return nullptr;
}

Workspace* WorkspaceManager::get_or_create_workspace(int index, Output* output) {
    Workspace* ws = get_workspace(index, output);
    if (!ws) {
        ws = create_workspace(index, output);
    }
    return ws;
}

void WorkspaceManager::focus_workspace(Workspace* workspace) {
    if (!workspace) return;

    Workspace* old = current_workspace_;
    current_workspace_ = workspace;
    workspace->set_active(true);
    if (old) {
        old->set_active(false);
    }

    for (auto& cb : focused_callbacks_) {
        cb(workspace);
    }
}

void WorkspaceManager::focus_workspace(int index, Output* output) {
    Workspace* ws = get_workspace(index, output);
    if (ws) {
        focus_workspace(ws);
    }
}

Workspace* WorkspaceManager::current_workspace_for_output(Output* output) const {
    if (!output) return current_workspace_;
    // Return the active workspace for this output
    for (auto& ws : workspaces_) {
        if (ws->output() == output && ws->active()) {
            return ws.get();
        }
    }
    return nullptr;
}

Workspace* WorkspaceManager::next_workspace(Output* output, bool wrap) const {
    if (!output) {
        if (!current_workspace_) return nullptr;
        auto it = std::find_if(workspaces_.begin(), workspaces_.end(),
            [this](const std::unique_ptr<Workspace>& w) { return w.get() == current_workspace_; });
        if (it == workspaces_.end()) return nullptr;
        ++it;
        if (it == workspaces_.end()) return wrap ? workspaces_.front().get() : nullptr;
        return it->get();
    }
    // Per-output workspace navigation
    auto ws_list = workspaces_for_output(output);
    if (ws_list.empty()) return nullptr;
    Workspace* current = current_workspace_for_output(output);
    if (!current) return ws_list.front();
    auto it = std::find(ws_list.begin(), ws_list.end(), current);
    if (it == ws_list.end()) return ws_list.front();
    ++it;
    if (it == ws_list.end()) return wrap ? ws_list.front() : nullptr;
    return *it;
}

Workspace* WorkspaceManager::prev_workspace(Output* output, bool wrap) const {
    if (!output) {
        if (!current_workspace_) return nullptr;
        auto it = std::find_if(workspaces_.begin(), workspaces_.end(),
            [this](const std::unique_ptr<Workspace>& w) { return w.get() == current_workspace_; });
        if (it == workspaces_.end()) return nullptr;
        if (it == workspaces_.begin()) return wrap ? workspaces_.back().get() : nullptr;
        --it;
        return it->get();
    }
    auto ws_list = workspaces_for_output(output);
    if (ws_list.empty()) return nullptr;
    Workspace* current = current_workspace_for_output(output);
    if (!current) return ws_list.back();
    auto it = std::find(ws_list.begin(), ws_list.end(), current);
    if (it == ws_list.end()) return ws_list.back();
    if (it == ws_list.begin()) return wrap ? ws_list.back() : nullptr;
    --it;
    return *it;
}

void WorkspaceManager::move_window_to_workspace(Window* window, Workspace* target) {
    if (!target) return;
    if (window->workspace()) {
        window->workspace()->remove_window(window);
    }
    target->add_window(window);
}

void WorkspaceManager::move_window_to_workspace(Window* window, int index, Output* output) {
    Workspace* target = get_or_create_workspace(index, output);
    move_window_to_workspace(window, target);
}

void WorkspaceManager::assign_workspaces_to_output(Output* output, const std::vector<int>& indices) {
    for (int idx : indices) {
        get_or_create_workspace(idx, output);
    }
}

std::vector<Workspace*> WorkspaceManager::workspaces_for_output(Output* output) const {
    std::vector<Workspace*> result;
    for (auto& ws : workspaces_) {
        if (ws->output() == output) {
            result.push_back(ws.get());
        }
    }
    return result;
}

void WorkspaceManager::apply_config(int count, bool per_monitor) {
    workspace_count_ = count;
    per_monitor_ = per_monitor;

    // Destroy excess workspaces
    while (static_cast<int>(workspaces_.size()) > count * (per_monitor_ ? compositor_->output_manager().outputs().size() : 1)) {
        destroy_workspace(workspaces_.back().get());
    }

    // Create missing workspaces
    if (per_monitor_) {
        for (auto* output : compositor_->output_manager().outputs()) {
            for (int i = 0; i < count; ++i) {
                get_or_create_workspace(i, output);
            }
        }
    } else {
        for (int i = 0; i < count; ++i) {
            get_or_create_workspace(i, nullptr);
        }
    }

    // Focus first workspace if none focused
    if (!current_workspace_ && !workspaces_.empty()) {
        focus_workspace(workspaces_.front().get());
    }
}

}  // namespace silenwm