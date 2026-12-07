#include "silenwm/core/xwayland.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/core/window.hpp"
#include "silenwm/common/logging.hpp"
#include <wayland-server-core.h>
#include <wlr/types/wlr_xwayland.h>

namespace silenwm {

Xwayland::Xwayland(Compositor* compositor)
    : compositor_(compositor) {
    xwayland_.reset(wlr_xwayland_create(compositor_->display(), compositor_->compositor()));
    if (!xwayland_) {
        LOG_WARN("Failed to create XWayland (may not be available)");
        return;
    }

    new_surface_listener_.init([this](wl_listener* listener, void* data) { on_new_surface(listener, data); });
    new_surface_listener_.add(&xwayland_->events.new_surface);

    ready_listener_.init([this](wl_listener* listener, void* data) { on_ready(listener, data); });
    ready_listener_.add(&xwayland_->events.ready);

    LOG_INFO("Created XWayland");
}

Xwayland::~Xwayland() = default;

void Xwayland::on_new_surface(wl_listener* listener, void* data) {
    auto* self = static_cast<Xwayland*>(listener->data);
    auto* surface = static_cast<wlr_xwayland_surface*>(data);

    // Create window for XWayland surface
    // This would need a special window type for XWayland
    LOG_DEBUG("New XWayland surface: {}", surface->title ? surface->title : "unknown");
}

void Xwayland::on_ready(wl_listener* listener, void* data) {
    LOG_INFO("XWayland ready");
}

}  // namespace silenwm