#include "silenwm/backend/wayland_backend.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

WaylandBackend::WaylandBackend(Compositor* compositor, const BackendOptions& options)
    : Backend(compositor, options) {
    wayland_display_ = options.wayland_display;
}

WaylandBackend::~WaylandBackend() = default;

bool WaylandBackend::start() {
    LOG_INFO("Starting Wayland backend{}", wayland_display_.empty() ? "" : " on " + wayland_display_);

    struct wlr_wayland_backend_options wlr_options = {
        .display = wayland_display_.empty() ? nullptr : wayland_display_.c_str(),
    };

    backend_.reset(wlr_wayland_backend_create(compositor_->display(), &wlr_options));
    if (!backend_) {
        LOG_ERROR("Failed to create Wayland backend");
        return false;
    }

    LOG_INFO("Wayland backend started successfully");
    return true;
}

void WaylandBackend::stop() {
    if (backend_) {
        wlr_backend_destroy(backend_.release());
    }
}

wlr_renderer* WaylandBackend::create_renderer() {
    return wlr_renderer_autocreate(backend_.get());
}

wlr_allocator* WaylandBackend::create_allocator() {
    return wlr_allocator_autocreate(backend_.get(), renderer_);
}

}  // namespace silenwm