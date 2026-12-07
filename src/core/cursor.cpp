#include "silenwm/core/cursor.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/common/logging.hpp"
#include <wayland-server-core.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_xcursor_manager.h>

namespace silenwm {

Cursor::Cursor(Compositor* compositor)
    : compositor_(compositor) {
    cursor_.reset(wlr_cursor_create());
    if (!cursor_) {
        LOG_ERROR("Failed to create cursor");
        return;
    }

    xcursor_manager_ = wlr_xcursor_manager_create(nullptr, 24);
    if (!xcursor_manager_) {
        LOG_WARN("Failed to create xcursor manager");
    }

    wlr_cursor_attach_output_layout(cursor_.get(), compositor_->output_layout());

    motion_listener_.init([this](wl_listener* listener, void* data) { on_motion(listener, data); });
    motion_listener_.add(&cursor_->events.motion);

    motion_absolute_listener_.init([this](wl_listener* listener, void* data) { on_motion_absolute(listener, data); });
    motion_absolute_listener_.add(&cursor_->events.motion_absolute);

    // Set default cursor
    if (xcursor_manager_) {
        wlr_xcursor_manager_load(xcursor_manager_, 1.0);
        set_image("left_ptr");
    }

    LOG_INFO("Created cursor");
}

Cursor::~Cursor() {
    if (xcursor_manager_) {
        wlr_xcursor_manager_destroy(xcursor_manager_);
    }
}

void Cursor::move(const PointF& position) {
    position_ = position;
    wlr_cursor_warp(cursor_.get(), nullptr, position.x, position.y);
}

void Cursor::move_relative(const PointF& delta) {
    position_.x += delta.x;
    position_.y += delta.y;
    wlr_cursor_move(cursor_.get(), nullptr, position_.x, position_.y);
}

void Cursor::warp(const PointF& position) {
    position_ = position;
    wlr_cursor_warp(cursor_.get(), nullptr, position.x, position.y);
}

void Cursor::warp_absolute(double x, double y, uint32_t width, uint32_t height) {
    position_.x = x * width;
    position_.y = y * height;
    wlr_cursor_warp_absolute(cursor_.get(), nullptr, position_.x, position_.y);
}

void Cursor::set_image(const std::string& name) {
    if (xcursor_manager_) {
        wlr_xcursor_manager_set_cursor_image(xcursor_manager_, name.c_str(), cursor_.get());
    }
}

void Cursor::set_surface(wlr_surface* surface, int32_t hotspot_x, int32_t hotspot_y) {
    if (surface) {
        wlr_cursor_set_surface(cursor_.get(), surface, hotspot_x, hotspot_y);
    } else {
        wlr_cursor_unset_image(cursor_.get());
    }
}

void Cursor::set_constraint(struct wlr_pointer_constraint_v1* constraint) {
    constraint_ = constraint;
    if (constraint) {
        wlr_pointer_constraint_v1_send_activated(constraint);
    }
}

void Cursor::clear_constraint() {
    if (constraint_) {
        wlr_pointer_constraint_v1_send_deactivated(constraint_);
        constraint_ = nullptr;
    }
}

void Cursor::on_motion(wl_listener* listener, void* data) {
    auto* self = static_cast<Cursor*>(listener->data);
    auto* event = static_cast<wlr_cursor_motion_event*>(data);
    PointF delta{event->delta_x, event->delta_y};
    self->position_.x += delta.x;
    self->position_.y += delta.y;

    if (self->motion_callback_) {
        self->motion_callback_(self->position_, delta);
    }
}

void Cursor::on_motion_absolute(wl_listener* listener, void* data) {
    auto* self = static_cast<Cursor*>(listener->data);
    auto* event = static_cast<wlr_cursor_motion_absolute_event*>(data);
    self->position_.x = event->x;
    self->position_.y = event->y;

    if (self->motion_absolute_callback_) {
        self->motion_absolute_callback_(self->position_);
    }
}

}  // namespace silenwm