#include "silenwm/core/window.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/core/workspace.hpp"
#include "silenwm/core/output.hpp"
#include "silenwm/core/scene.hpp"
#include "silenwm/common/logging.hpp"
#include <wayland-server-core.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/types/wlr_xdg_toplevel.h>
#include <wlr/types/wlr_surface.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_xdg_surface.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>

namespace silenwm {

static uint64_t next_window_id = 1;

Window::Window(Compositor* compositor, wlr_xdg_toplevel* toplevel)
    : compositor_(compositor)
    , id_(next_window_id++)
    , toplevel_(toplevel)
    , xdg_surface_(toplevel->base)
    , surface_(toplevel->base->surface) {

    title_ = toplevel->title ? toplevel->title : "Untitled";
    app_id_ = toplevel->app_id ? toplevel->app_id : "unknown";

    // Determine window type
    if (toplevel->parent) {
        type_ = WindowType::Dialog;
    } else {
        type_ = WindowType::Toplevel;
    }

    // Set up listeners
    map_listener_.init([this](wl_listener* listener, void* data) { on_map(listener, data); });
    map_listener_.add(&xdg_surface_->events.map);

    unmap_listener_.init([this](wl_listener* listener, void* data) { on_unmap(listener, data); });
    unmap_listener_.add(&xdg_surface_->events.unmap);

    destroy_listener_.init([this](wl_listener* listener, void* data) { on_destroy(listener, data); });
    destroy_listener_.add(&xdg_surface_->events.destroy);

    request_maximize_listener_.init([this](wl_listener* listener, void* data) { on_request_maximize(listener, data); });
    request_maximize_listener_.add(&toplevel_->events.request_maximize);

    request_fullscreen_listener_.init([this](wl_listener* listener, void* data) { on_request_fullscreen(listener, data); });
    request_fullscreen_listener_.add(&toplevel_->events.request_fullscreen);

    request_minimize_listener_.init([this](wl_listener* listener, void* data) { on_request_minimize(listener, data); });
    request_minimize_listener_.add(&toplevel_->events.request_minimize);

    request_move_listener_.init([this](wl_listener* listener, void* data) { on_request_move(listener, data); });
    request_move_listener_.add(&toplevel_->events.request_move);

    request_resize_listener_.init([this](wl_listener* listener, void* data) { on_request_resize(listener, data); });
    request_resize_listener_.add(&toplevel_->events.request_resize);

    set_title_listener_.init([this](wl_listener* listener, void* data) { on_set_title(listener, data); });
    set_title_listener_.add(&toplevel_->events.set_title);

    set_app_id_listener_.init([this](wl_listener* listener, void* data) { on_set_app_id(listener, data); });
    set_app_id_listener_.add(&toplevel_->events.set_app_id);

    new_popup_listener_.init([this](wl_listener* listener, void* data) { on_new_popup(listener, data); });
    new_popup_listener_.add(&xdg_surface_->events.new_popup);

    acknowledge_configure_listener_.init([this](wl_listener* listener, void* data) { on_acknowledge_configure(listener, data); });
    acknowledge_configure_listener_.add(&xdg_surface_->events.acknowledge_configure);

    // Create scene tree
    scene_tree_ = compositor_->scene_manager().create_tree(nullptr);
    content_tree_ = compositor_->scene_manager().create_tree(scene_tree_);

    // Create surface in scene
    wlr_scene_surface_create(content_tree_, surface_);

    // Create border
    const int border_width = compositor_->config().window.border_width;
    if (border_width > 0) {
        border_top_ = compositor_->scene_manager().create_rect(scene_tree_, {0, border_width}, compositor_->config().theme.border_color);
        border_bottom_ = compositor_->scene_manager().create_rect(scene_tree_, {0, border_width}, compositor_->config().theme.border_color);
        border_left_ = compositor_->scene_manager().create_rect(scene_tree_, {border_width, 0}, compositor_->config().theme.border_color);
        border_right_ = compositor_->scene_manager().create_rect(scene_tree_, {border_width, 0}, compositor_->config().theme.border_color);
    }

    // Set user data for foreign toplevel
    toplevel_->data = this;

    LOG_INFO("Created window {}: {} ({})", id_, title_, app_id_);
}

Window::~Window() {
    if (scene_tree_) {
        wlr_scene_node_destroy(&scene_tree_->node);
    }
    LOG_INFO("Destroyed window {}: {}", id_, title_);
}

void Window::set_geometry(const Rect& geom) {
    Rect old_geom = geometry_;
    geometry_ = geom;

    // Update scene tree position
    wlr_scene_node_set_position(&scene_tree_->node, geom.x, geom.y);

    // Update borders
    update_border();

    // Notify callbacks
    for (auto& cb : geometry_callbacks_) {
        cb(old_geom, geom);
    }
}

void Window::apply_pending_geometry() {
    if (pending_geometry_.width > 0 && pending_geometry_.height > 0) {
        set_geometry(pending_geometry_);
    }
}

void Window::set_state(WindowState state, bool enabled) {
    WindowState old_state = state_;
    if (enabled) {
        state_ |= state;
    } else {
        state_ &= ~state;
    }

    if (old_state != state_) {
        for (auto& cb : state_callbacks_) {
            cb(old_state, state_);
        }
    }
}

void Window::toggle_floating() {
    if (floating()) {
        set_state(WindowState::Floating, false);
        set_state(WindowState::Tiled, true);
        apply_pending_geometry();
    } else {
        saved_geometry_ = geometry_;
        set_state(WindowState::Floating, true);
        set_state(WindowState::Tiled, false);
    }
    if (workspace_) {
        workspace_->layout();
    }
}

void Window::toggle_fullscreen() {
    if (fullscreen()) {
        set_state(WindowState::Fullscreen, false);
        set_geometry(saved_geometry_);
    } else {
        saved_geometry_ = geometry_;
        set_state(WindowState::Fullscreen, true);
        if (output_) {
            set_geometry(output_->geometry());
        }
    }
    wlr_xdg_toplevel_set_fullscreen(toplevel_, fullscreen());
}

void Window::toggle_maximized() {
    if (maximized()) {
        set_state(WindowState::Maximized, false);
        set_geometry(saved_geometry_);
    } else {
        saved_geometry_ = geometry_;
        set_state(WindowState::Maximized, true);
        if (output_) {
            set_geometry(output_->geometry());
        }
    }
    wlr_xdg_toplevel_set_maximized(toplevel_, maximized());
}

void Window::activate(bool active) {
    if (active) {
        set_state(WindowState::Activated, true);
        compositor_->focus_window(this);
        wlr_xdg_toplevel_set_activated(toplevel_, true);
    } else {
        set_state(WindowState::Activated, false);
        wlr_xdg_toplevel_set_activated(toplevel_, false);
    }
}

void Window::close() {
    wlr_xdg_toplevel_send_close(toplevel_);
    for (auto& cb : close_callbacks_) {
        cb();
    }
}

void Window::move_to_workspace(Workspace* workspace) {
    if (workspace_ == workspace) return;

    if (workspace_) {
        workspace_->remove_window(this);
    }
    workspace_ = workspace;
    if (workspace_) {
        workspace_->add_window(this);
    }
}

void Window::move_to_output(Output* output) {
    output_ = output;
    if (workspace_) {
        workspace_->layout();
    }
}

void Window::bring_to_front() {
    wlr_scene_node_reparent(&scene_tree_->node, compositor_->scene_manager().layer_tree(LayerShellLayer::Overlay));
}

void Window::send_to_back() {
    wlr_scene_node_reparent(&scene_tree_->node, compositor_->scene_manager().layer_tree(LayerShellLayer::Bottom));
}

void Window::update_border() {
    const int border_width = compositor_->config().window.border_width;
    if (border_width <= 0) return;

    if (border_top_) {
        wlr_scene_rect_set_size(border_top_, geometry_.width, border_width);
        wlr_scene_node_set_position(&border_top_->node, 0, -border_width);
    }
    if (border_bottom_) {
        wlr_scene_rect_set_size(border_bottom_, geometry_.width, border_width);
        wlr_scene_node_set_position(&border_bottom_->node, 0, geometry_.height);
    }
    if (border_left_) {
        wlr_scene_rect_set_size(border_left_, border_width, geometry_.height);
        wlr_scene_node_set_position(&border_left_->node, -border_width, 0);
    }
    if (border_right_) {
        wlr_scene_rect_set_size(border_right_, border_width, geometry_.height);
        wlr_scene_node_set_position(&border_right_->node, geometry_.width, 0);
    }
}

void Window::set_border_color(const Color& color) {
    if (border_top_) {
        wlr_scene_rect_set_color(border_top_, color.r, color.g, color.b, color.a);
    }
    if (border_bottom_) {
        wlr_scene_rect_set_color(border_bottom_, color.r, color.g, color.b, color.a);
    }
    if (border_left_) {
        wlr_scene_rect_set_color(border_left_, color.r, color.g, color.b, color.a);
    }
    if (border_right_) {
        wlr_scene_rect_set_color(border_right_, color.r, color.g, color.b, color.a);
    }
}

// Static callbacks
void Window::on_map(wl_listener* listener, void* data) {
    auto* self = static_cast<Window*>(listener->data);
    self->mapped_ = true;
    self->activate(true);

    // Add to current workspace
    if (!self->workspace_) {
        auto* current_ws = self->compositor_->current_workspace();
        if (current_ws) {
            self->move_to_workspace(current_ws);
        }
    }

    // Determine output
    if (!self->output_) {
        self->output_ = self->compositor_->output_at({self->geometry_.x, self->geometry_.y});
    }

    // Set initial geometry if not set
    if (self->geometry_.width == 0 || self->geometry_.height == 0) {
        int width = self->surface_->current.width;
        int height = self->surface_->current.height;
        if (width == 0) width = 800;
        if (height == 0) height = 600;
        self->set_geometry({0, 0, width, height});
    }

    self->update_border();

    // Notify foreign toplevel manager
    if (self->compositor_->foreign_toplevel_manager_obj().supports_foreign_toplevel()) {
        self->compositor_->foreign_toplevel_manager_obj().add_toplevel(self);
    }

    self->compositor_->broadcast_event("window_opened",
        "{\"id\":" + std::to_string(self->id_) + ",\"title\":\"" + self->title_ + "\",\"app_id\":\"" + self->app_id_ + "\"}");

    LOG_INFO("Window {} mapped: {}", self->id_, self->title_);
}

void Window::on_unmap(wl_listener* listener, void* data) {
    auto* self = static_cast<Window*>(listener->data);
    self->mapped_ = false;
    self->set_state(WindowState::Activated, false);

    // Remove from workspace
    if (self->workspace_) {
        self->workspace_->remove_window(self);
        self->workspace_ = nullptr;
    }

    // Notify foreign toplevel manager
    self->compositor_->foreign_toplevel_manager_obj().remove_toplevel(self);

    self->compositor_->broadcast_event("window_closed",
        "{\"id\":" + std::to_string(self->id_) + "}");

    LOG_INFO("Window {} unmapped: {}", self->id_, self->title_);
}

void Window::on_destroy(wl_listener* listener, void* data) {
    auto* self = static_cast<Window*>(listener->data);
    self->compositor_->remove_window(self);
    // Window will be deleted by compositor
    LOG_INFO("Window {} destroyed: {}", self->id_, self->title_);
}

void Window::on_request_maximize(wl_listener* listener, void* data) {
    auto* self = static_cast<Window*>(listener->data);
    self->toggle_maximized();
}

void Window::on_request_fullscreen(wl_listener* listener, void* data) {
    auto* self = static_cast<Window*>(listener->data);
    self->toggle_fullscreen();
}

void Window::on_request_minimize(wl_listener* listener, void* data) {
    auto* self = static_cast<Window*>(listener->data);
    self->set_state(WindowState::Minimized, true);
    self->activate(false);
    // Minimized windows are hidden from layout
    if (self->workspace_) {
        self->workspace_->layout();
    }
}

void Window::on_request_move(wl_listener* listener, void* data) {
    auto* self = static_cast<Window*>(listener->data);
    auto* event = static_cast<wlr_xdg_toplevel_move_event*>(data);
    // Start interactive move
    self->compositor_->seat_manager().set_pointer_focus(self, {event->x, event->y});
    // Implementation would start a drag operation
}

void Window::on_request_resize(wl_listener* listener, void* data) {
    auto* self = static_cast<Window*>(listener->data);
    auto* event = static_cast<wlr_xdg_toplevel_resize_event*>(data);
    // Start interactive resize
    // Implementation would start a resize operation
}

void Window::on_set_title(wl_listener* listener, void* data) {
    auto* self = static_cast<Window*>(listener->data);
    self->title_ = self->toplevel_->title ? self->toplevel_->title : "Untitled";
    self->compositor_->broadcast_event("window_title_changed",
        "{\"id\":" + std::to_string(self->id_) + ",\"title\":\"" + self->title_ + "\"}");
    LOG_DEBUG("Window {} title changed: {}", self->id_, self->title_);
}

void Window::on_set_app_id(wl_listener* listener, void* data) {
    auto* self = static_cast<Window*>(listener->data);
    self->app_id_ = self->toplevel_->app_id ? self->toplevel_->app_id : "unknown";
    LOG_DEBUG("Window {} app_id changed: {}", self->id_, self->app_id_);
}

void Window::on_new_popup(wl_listener* listener, void* data) {
    auto* self = static_cast<Window*>(listener->data);
    // Popups are handled by xdg_shell
}

void Window::on_acknowledge_configure(wl_listener* listener, void* data) {
    auto* self = static_cast<Window*>(listener->data);
    // Client acknowledged configure, can send next one
}

}  // namespace silenwm