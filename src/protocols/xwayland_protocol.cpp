#include "silenwm/core/xwayland.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

Xwayland::Xwayland(Compositor* compositor)
    : compositor_(compositor) {
    xwayland_.reset(wlr_xwayland_create(compositor->display(), compositor->compositor(), true));
    if (!xwayland_) {
        LOG_ERROR("Failed to create XWayland");
        return;
    }

    new_surface_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<Xwayland*>(listener->data);
        auto* surface = static_cast<wlr_xwayland_surface*>(data);
        for (auto& cb : self->new_surface_callbacks_) {
            cb(surface);
        }
    });
    new_surface_listener_.add(&xwayland_->events.new_surface);

    ready_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<Xwayland*>(listener->data);
        self->running_ = true;
        self->display_name_ = self->xwayland_->display_name;
        for (auto& cb : self->ready_callbacks_) {
            cb();
        }
    });
    ready_listener_.add(&xwayland_->events.ready);
}

Xwayland::~Xwayland() = default;

bool Xwayland::start() {
    if (running_) return true;

    const char* display = wlr_xwayland_get_display(xwayland_.get());
    if (!display) {
        LOG_ERROR("Failed to get XWayland display");
        return false;
    }

    display_name_ = display;
    running_ = true;

    // Set DISPLAY environment variable for clients
    setenv("DISPLAY", display_name_.c_str(), 1);

    return true;
}

void Xwayland::stop() {
    if (!running_) return;

    running_ = false;
    unsetenv("DISPLAY");
}

}  // namespace silenwm