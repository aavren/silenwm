#include "silenwm/core/layer_shell.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

LayerSurface::LayerSurface(Compositor* compositor, wlr_layer_surface_v1* layer_surface)
    : compositor_(compositor), layer_surface_(layer_surface) {
    output_ = nullptr;  // Would get from layer_surface->output

    map_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<LayerSurface*>(listener->data);
        self->mapped_ = true;
        for (auto& cb : self->map_callbacks_) cb();
    });
    map_listener_.add(&layer_surface_->events.map);

    unmap_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<LayerSurface*>(listener->data);
        self->mapped_ = false;
        for (auto& cb : self->unmap_callbacks_) cb();
    });
    unmap_listener_.add(&layer_surface_->events.unmap);

    destroy_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<LayerSurface*>(listener->data);
        for (auto& cb : self->destroy_callbacks_) cb();
    });
    destroy_listener_.add(&layer_surface_->events.destroy);

    configure_listener_.init([](wl_listener* listener, void* data) {
        // Handle configure
    });
    configure_listener_.add(&layer_surface_->events.configure);

    acknowledge_configure_listener_.init([](wl_listener* listener, void* data) {
        // Handle ack configure
    });
    acknowledge_configure_listener_.add(&layer_surface_->events.acknowledge_configure);
}

LayerSurface::~LayerSurface() = default;

void LayerSurface::configure(const LayerSurfaceConfig& config) {
    config_ = config;
    // Apply config to layer surface
}

void LayerSurface::set_geometry(const Rect& geom) {
    geometry_ = geom;
    wlr_layer_surface_v1_set_size(layer_surface_, geom.width, geom.height);
}

void LayerSurface::set_layer(LayerShellLayer layer) {
    pending_layer_ = static_cast<uint32_t>(layer);
    wlr_layer_surface_v1_set_layer(layer_surface_, pending_layer_);
}

void LayerSurface::set_anchor(uint32_t anchor) {
    wlr_layer_surface_v1_set_anchor(layer_surface_, anchor);
}

void LayerSurface::set_exclusive_zone(int32_t zone) {
    wlr_layer_surface_v1_set_exclusive_zone(layer_surface_, zone);
}

void LayerSurface::set_size(const Size& size) {
    wlr_layer_surface_v1_set_size(layer_surface_, size.width, size.height);
}

void LayerSurface::set_margins(int32_t top, int32_t right, int32_t bottom, int32_t left) {
    wlr_layer_surface_v1_set_margin(layer_surface_, top, right, bottom, left);
}

LayerShell::LayerShell(Compositor* compositor)
    : compositor_(compositor) {
    layer_shell_.reset(wlr_layer_shell_v1_create(compositor->display(), LAYER_SHELL_VERSION));
    if (!layer_shell_) {
        LOG_ERROR("Failed to create layer shell");
        return;
    }

    new_layer_surface_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<LayerShell*>(listener->data);
        auto* layer_surface = static_cast<wlr_layer_surface_v1*>(data);
        auto* surface = self->create_layer_surface(layer_surface);
        for (auto& cb : self->new_layer_surface_callbacks_) {
            cb(surface);
        }
    });
    new_layer_surface_listener_.add(&layer_shell_->events.new_layer_surface);
}

LayerShell::~LayerShell() = default;

LayerSurface* LayerShell::create_layer_surface(wlr_layer_surface_v1* layer_surface) {
    auto surface = std::make_unique<LayerSurface>(compositor_, layer_surface);
    LayerSurface* ptr = surface.get();
    layer_surfaces_.push_back(std::move(surface));
    return ptr;
}

void LayerShell::destroy_layer_surface(LayerSurface* surface) {
    auto it = std::find_if(layer_surfaces_.begin(), layer_surfaces_.end(),
        [surface](const std::unique_ptr<LayerSurface>& s) { return s.get() == surface; });
    if (it != layer_surfaces_.end()) {
        layer_surfaces_.erase(it);
    }
}

LayerSurface* LayerShell::layer_surface_for_output(Output* output, LayerShellLayer layer) const {
    for (const auto& surface : layer_surfaces_) {
        if (surface->output() == output && surface->layer() == layer) {
            return surface.get();
        }
    }
    return nullptr;
}

}  // namespace silenwm