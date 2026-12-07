#include "silenwm/backend/session.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

Session::Session() = default;

Session::~Session() = default;

bool Session::open(const char* seat) {
    session_.reset(wlr_session_create(seat));
    if (!session_) {
        LOG_ERROR("Failed to create session");
        return false;
    }

    active_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<Session*>(listener->data);
        self->active_ = wlr_session_active(self->session_.get());
        for (auto& cb : self->active_callbacks_) {
            cb(self->active_);
        }
    });
    active_listener_.add(&session_->events.active);

    vt_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<Session*>(listener->data);
        self->vt_ = wlr_session_vt(self->session_.get());
        for (auto& cb : self->vt_callbacks_) {
            cb(self->vt_);
        }
    });
    vt_listener_.add(&session_->events.vt);

    device_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<Session*>(listener->data);
        auto* event = static_cast<wlr_session_device_event*>(data);
        if (event->type == WLR_SESSION_DEVICE_ADDED) {
            for (auto& cb : self->device_added_callbacks_) {
                cb(event->path, event->fd);
            }
        } else {
            for (auto& cb : self->device_removed_callbacks_) {
                cb(event->path, event->fd);
            }
        }
    });
    device_listener_.add(&session_->events.device);

    return true;
}

void Session::close() {
    session_.reset();
}

bool Session::change_vt(int vt) {
    return wlr_session_change_vt(session_.get(), vt);
}

int Session::open_device(const char* path) {
    return wlr_session_open_file(session_.get(), path);
}

void Session::close_device(int fd) {
    wlr_session_close_file(session_.get(), fd);
}

}  // namespace silenwm