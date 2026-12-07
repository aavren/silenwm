#include "silenwm/core/layer_shell.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/core/output.hpp"
#include "silenwm/core/scene.hpp"
#include "silenwm/common/logging.hpp"
#include <wayland-server-core.h>
#include <wlr/types/wlr_layer_shell_v1.h>

namespace silenwm {

LayerSurface::LayerSurface(Compositor* compositor, wlr_layer_surface_v1* layer_surface)
    : compositor_(compositor)
    , layer_surface_(layer_surface) {
    layer_surface_->data = this;

    // Set up listeners
    map_listener_.init([this](wl_listener* listener, void* data) { on_map(listener, data); });
    map_listener_.add(&layer_surface_->surface->events.map);

    unmap_listener_.init([this](wl_listener* listener, void* data) { on_unmap(listener, data); });
    unmap_listener_.add(&layer_surface_->surface->events.unmap);

    destroy_listener_.init([this](wl_listener* listener, void* data) { on_destroy(listener, data); });
    destroy_listener_.add(&layer_surface_->surface->events.destroy);

    configure_listener_.init([this](wl_listener* listener, void* data) { on_configure(listener, data); });
    configure_listener_.add(&layer_surface_->events.configure);

    closed_listener_.init([this](wl_listener* listener, void* data) { on_closed(listener, data); });
    closed_listener_.add(&layer_surface_->events.closed);

    output_ = nullptr;
    if (layer_surface_->output) {
        output_ = static_cast<Output*>(layer_surface_->output->data);
    }

    layer_ = static_cast<LayerShellLayer>(layer_surface_->current.layer);
    namespace_ = layer_surface_->current.namespace ? layer_surface_->current.namespace : "";
}

LayerSurface::~LayerSurface() {
    if (scene_tree_) {
        wlr_scene_node_destroy(&scene_tree_->node);
    }
}

void LayerSurface::configure(const Rect& geom) {
    geometry_ = geom;
    wlr_layer_surface_v1_configure(layer_surface_, geom.width, geom.height);
}

void LayerSurface::close() {
    wlr_layer_surface_v1_close(layer_surface_);
}

void LayerSurface::on_map(wl_listener* listener, void* data) {
    auto* self = static_cast<LayerSurface*>(listener->data);
    self->mapped_ = true;

    // Create scene tree in appropriate layer
    self->scene_tree_ = self->compositor_->scene_manager().layer_tree(self->layer_);
    if (self->scene_tree_) {
        wlr_scene_surface_create(self->scene_tree_, self->layer_surface_->surface);
    }

    // Add to output
    if (self->output_) {
        self->output_->layer_surfaces_[static_cast<int>(self->layer_)].push_back(self);
    }

    self->compositor_->broadcast_event("layer_surface_mapped",
        "{\"namespace\":\"" + self->namespace_ + "\",\"layer\":" + std::to_string(static_cast<int>(self->layer_)) + "}");
}

void LayerSurface::on_unmap(wl_listener* listener, void* data) {
    auto* self = static_cast<LayerSurface*>(listener->data);
    self->mapped_ = false;

    if (self->scene_tree_) {
        wlr_scene_node_destroy(&self->scene_tree_->node);
        self->scene_tree_ = nullptr;
    }

    // Remove from output
    if (self->output_) {
        auto& vec = self->output_->layer_surfaces_[static_cast<int>(self->layer_)];
        auto it = std::find(vec.begin(), vec.end(), self);
        if (it != vec.end()) {
            vec.erase(it);
        }
    }

    self->compositor_->broadcast_event("layer_surface_unmapped",
        "{\"namespace\":\"" + self->namespace_ + "\"}");
}

void LayerSurface::on_destroy(wl_listener* listener, void* data) {
    auto* self = static_cast<LayerSurface*>(listener->data);
    // LayerShell will handle cleanup
}

void LayerSurface::on_configure(wl_listener* listener, void* data) {
    auto* self = static_cast<LayerSurface*>(listener->data);
    auto* event = static_cast<wlr_layer_surface_v1_configure_event*>(data);
    self->geometry_ = {event->x, event->y, event->width, event->height};
    if (self->scene_tree_) {
        wlr_scene_node_set_position(&self->scene_tree_->node, self->geometry_.x, self->geometry_.y);
    }
}

void LayerSurface::on_closed(wl_listener* listener, void* data) {
    auto* self = static_cast<LayerSurface*>(listener->data);
    self->compositor_->layer_shell_manager().remove_layer_surface(self);
}

LayerShell::LayerShell(Compositor* compositor)
    : compositor_(compositor) {
    layer_shell_.reset(wlr_layer_shell_v1_create(compositor_->display()));
    if (!layer_shell_) {
        LOG_ERROR("Failed to create layer-shell");
        return;
    }

    new_surface_listener_.init([this](wl_listener* listener, void* data) { on_new_surface(listener, data); });
    new_surface_listener_.add(&layer_shell_->events.new_surface);

    LOG_INFO("Created layer-shell");
}

LayerShell::~LayerShell() = default;

LayerSurface* LayerShell::create_layer_surface(wlr_layer_surface_v1* layer_surface) {
    auto surface = std::make_unique<LayerSurface>(compositor_, layer_surface);
    LayerSurface* ptr = surface.get();
    surfaces_.push_back(std::move(surface));
    return ptr;
}

void LayerShell::remove_layer_surface(LayerSurface* surface) {
    auto it = std::find_if(surfaces_.begin(), surfaces_.end(),
        [surface](const std::unique_ptr<LayerSurface>& s) { return s.get() == surface; });
    if (it != surfaces_.end()) {
        surfaces_.erase(it);
    }
}

void LayerShell::on_new_surface(wl_listener* listener, void* data) {
    auto* self = static_cast<LayerShell*>(listener->data);
    auto* layer_surface = static_cast<wlr_layer_surface_v1*>(data);
    self->create_layer_surface(layer_surface);
}

}  // namespace silenwm