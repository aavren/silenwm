#include "silenwm/core/seat.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/core/window.hpp"
#include "silenwm/common/logging.hpp"
#include <wayland-server-core.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_input_device.h>
#include <xkbcommon/xkbcommon.h>

namespace silenwm {

Seat::Seat(Compositor* compositor)
    : compositor_(compositor) {
    seat_.reset(wlr_seat_create(compositor_->display(), "silenwm"));
    if (!seat_) {
        LOG_ERROR("Failed to create seat");
        return;
    }

    name_ = "silenwm";

    // Set up seat listeners
    request_set_cursor_listener_.init([this](wl_listener* listener, void* data) { on_request_set_cursor(listener, data); });
    request_set_cursor_listener_.add(&seat_->events.request_set_cursor);

    request_set_selection_listener_.init([this](wl_listener* listener, void* data) { on_request_set_selection(listener, data); });
    request_set_selection_listener_.add(&seat_->events.request_set_selection);

    start_drag_listener_.init([this](wl_listener* listener, void* data) { on_start_drag(listener, data); });
    start_drag_listener_.add(&seat_->events.start_drag);

    // Create default keymap
    xkb_rule_names rules = {
        .layout = "us",
        .variant = "",
        .options = "",
    };
    keymap_.reset(xkb_keymap_new_from_names(compositor_->xkb_context(), &rules, XKB_KEYMAP_COMPILE_NO_FLAGS));
    if (keymap_) {
        xkb_state_.reset(xkb_state_new(keymap_.get()));
    }

    LOG_INFO("Created seat: {}", name_);
}

Seat::~Seat() = default;

void Seat::set_keyboard_focus(Window* window) {
    keyboard_focus_ = window;

    if (window && window->surface()) {
        wlr_seat_keyboard_notify_enter(seat_.get(), window->surface(), nullptr, 0, nullptr);
    } else {
        wlr_seat_keyboard_clear_focus(seat_.get());
    }
}

void Seat::set_pointer_focus(Window* window, const PointF& position) {
    pointer_focus_ = window;
    pointer_position_ = position;
}

void Seat::update_capabilities() {
    uint32_t caps = WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD;
    // Check for touch
    // for (auto* device : ...) if (wlr_input_device_is_touch(device)) caps |= WL_SEAT_CAPABILITY_TOUCH;
    wlr_seat_set_capabilities(seat_.get(), caps);
}

void Seat::add_input_device(wlr_input_device* device) {
    wlr_seat_set_capabilities(seat_.get(), wlr_seat_get_capabilities(seat_.get()));

    switch (device->type) {
        case WLR_INPUT_DEVICE_KEYBOARD: {
            auto keyboard = std::make_unique<Keyboard>(this, wlr_keyboard_from_input_device(device));
            keyboard_ = std::move(keyboard);
            LOG_INFO("Added keyboard: {}", device->name);
            break;
        }
        case WLR_INPUT_DEVICE_POINTER: {
            auto pointer = std::make_unique<Pointer>(this, wlr_pointer_from_input_device(device));
            pointer_ = std::move(pointer);
            LOG_INFO("Added pointer: {}", device->name);
            break;
        }
        case WLR_INPUT_DEVICE_TOUCH:
            LOG_INFO("Added touch device: {}", device->name);
            break;
        case WLR_INPUT_DEVICE_TABLET_TOOL:
            LOG_INFO("Added tablet tool: {}", device->name);
            break;
        case WLR_INPUT_DEVICE_TABLET_PAD:
            LOG_INFO("Added tablet pad: {}", device->name);
            break;
        case WLR_INPUT_DEVICE_SWITCH:
            LOG_INFO("Added switch device: {}", device->name);
            break;
    }

    update_capabilities();
}

void Seat::remove_input_device(wlr_input_device* device) {
    switch (device->type) {
        case WLR_INPUT_DEVICE_KEYBOARD:
            keyboard_.reset();
            break;
        case WLR_INPUT_DEVICE_POINTER:
            pointer_.reset();
            break;
        default:
            break;
    }
    update_capabilities();
}

void Seat::set_keyboard_keymap(xkb_keymap* keymap) {
    keymap_.reset(xkb_keymap_ref(keymap));
    xkb_state_.reset(xkb_state_new(keymap_.get()));
    if (keyboard_) {
        wlr_keyboard_set_keymap(keyboard_->wlr_keyboard(), keymap_.get());
    }
}

void Seat::on_request_set_cursor(wl_listener* listener, void* data) {
    auto* self = static_cast<Seat*>(listener->data);
    auto* event = static_cast<wlr_seat_pointer_request_set_cursor_event*>(data);
    wlr_cursor* cursor = self->compositor_->cursor();
    if (event->surface) {
        wlr_cursor_set_surface(cursor, event->surface, event->hotspot_x, event->hotspot_y);
    } else {
        wlr_cursor_unset_image(cursor);
    }
}

void Seat::on_request_set_selection(wl_listener* listener, void* data) {
    auto* self = static_cast<Seat*>(listener->data);
    auto* event = static_cast<wlr_seat_request_set_selection_event*>(data);
    wlr_seat_set_selection(self->seat_.get(), event->source, event->serial);
}

void Seat::on_start_drag(wl_listener* listener, void* data) {
    auto* self = static_cast<Seat*>(listener->data);
    auto* event = static_cast<wlr_seat_request_start_drag_event*>(data);
    wlr_seat_start_pointer_drag(self->seat_.get(), event->drag, event->serial);
}

// Keyboard implementation
Keyboard::Keyboard(Seat* seat, wlr_keyboard* wlr_keyboard)
    : seat_(seat)
    , wlr_keyboard_(wlr_keyboard) {
    name_ = wlr_keyboard_->name ? wlr_keyboard_->name : "unknown";

    key_listener_.init([this](wl_listener* listener, void* data) { on_key(listener, data); });
    key_listener_.add(&wlr_keyboard_->events.key);

    modifiers_listener_.init([this](wl_listener* listener, void* data) { on_modifiers(listener, data); });
    modifiers_listener_.add(&wlr_keyboard_->events.modifiers);

    keymap_listener_.init([this](wl_listener* listener, void* data) { on_keymap(listener, data); });
    keymap_listener_.add(&wlr_keyboard_->events.keymap);

    repeat_info_listener_.init([this](wl_listener* listener, void* data) { on_repeat_info(listener, data); });
    repeat_info_listener_.add(&wlr_keyboard_->events.repeat_info);

    // Set keymap
    if (seat_->keymap()) {
        wlr_keyboard_set_keymap(wlr_keyboard_, seat_->keymap());
    }

    LOG_INFO("Created keyboard: {}", name_);
}

Keyboard::~Keyboard() = default;

void Keyboard::handle_key(uint32_t keycode, bool pressed) {
    uint32_t mods = modifiers();
    xkb_keysym_t keysym = xkb_state_key_get_one_sym(seat_->xkb_state(), keycode + 8);

    for (auto& cb : key_callbacks_) {
        if (cb(keycode, pressed, mods, keysym)) {
            return; // Event handled
        }
    }
}

void Keyboard::update_modifiers() {
    wlr_keyboard_notify_modifiers(wlr_keyboard_, &wlr_keyboard_->modifiers);
}

uint32_t Keyboard::modifiers() const {
    return wlr_keyboard_->modifiers.mods;
}

void Keyboard::set_repeat_rate(int rate, int delay) {
    wlr_keyboard_set_repeat_info(wlr_keyboard_, rate, delay);
}

bool Keyboard::set_keymap(const std::string& layout, const std::string& variant, const std::string& options) {
    xkb_rule_names rules = {
        .layout = layout.c_str(),
        .variant = variant.c_str(),
        .options = options.c_str(),
    };
    UniqueXkbKeymap new_keymap(xkb_keymap_new_from_names(seat_->compositor_->xkb_context(), &rules, XKB_KEYMAP_COMPILE_NO_FLAGS));
    if (!new_keymap) {
        LOG_ERROR("Failed to create keymap");
        return false;
    }
    seat_->set_keyboard_keymap(new_keymap.get());
    return true;
}

void Keyboard::on_key(wl_listener* listener, void* data) {
    auto* self = static_cast<Keyboard*>(listener->data);
    auto* event = static_cast<wlr_keyboard_key_event*>(data);
    uint32_t keycode = event->keycode + 8; // libinput keycodes are offset by 8
    bool pressed = event->state == WL_KEYBOARD_KEY_STATE_PRESSED;
    self->handle_key(keycode, pressed);
}

void Keyboard::on_modifiers(wl_listener* listener, void* data) {
    auto* self = static_cast<Keyboard*>(listener->data);
    self->update_modifiers();
}

void Keyboard::on_keymap(wl_listener* listener, void* data) {
    auto* self = static_cast<Keyboard*>(listener->data);
    auto* event = static_cast<wlr_keyboard_keymap_event*>(data);
    wlr_keyboard_set_keymap(self->wlr_keyboard_, event->keymap);
}

void Keyboard::on_repeat_info(wl_listener* listener, void* data) {
    // Repeat info changed
}

// Pointer implementation
Pointer::Pointer(Seat* seat, wlr_pointer* wlr_pointer)
    : seat_(seat)
    , wlr_pointer_(wlr_pointer) {
    name_ = wlr_pointer_->name ? wlr_pointer_->name : "unknown";

    motion_listener_.init([this](wl_listener* listener, void* data) { on_motion(listener, data); });
    motion_listener_.add(&wlr_pointer_->events.motion);

    motion_absolute_listener_.init([this](wl_listener* listener, void* data) { on_motion_absolute(listener, data); });
    motion_absolute_listener_.add(&wlr_pointer_->events.motion_absolute);

    button_listener_.init([this](wl_listener* listener, void* data) { on_button(listener, data); });
    button_listener_.add(&wlr_pointer_->events.button);

    axis_listener_.init([this](wl_listener* listener, void* data) { on_axis(listener, data); });
    axis_listener_.add(&wlr_pointer_->events.axis);

    LOG_INFO("Created pointer: {}", name_);
}

Pointer::~Pointer() = default;

void Pointer::on_motion(wl_listener* listener, void* data) {
    auto* self = static_cast<Pointer*>(listener->data);
    auto* event = static_cast<wlr_pointer_motion_event*>(data);
    PointF delta{event->delta_x, event->delta_y};
    PointF position = self->seat_->pointer_position_;
    position.x += delta.x;
    position.y += delta.y;
    self->seat_->pointer_position_ = position;

    for (auto& cb : self->motion_callbacks_) {
        cb(position, delta);
    }

    wlr_seat_pointer_notify_motion(self->seat_->wlr_seat(), event->time_msec, position.x, position.y);
}

void Pointer::on_motion_absolute(wl_listener* listener, void* data) {
    auto* self = static_cast<Pointer*>(listener->data);
    auto* event = static_cast<wlr_pointer_motion_absolute_event*>(data);
    PointF position{event->x, event->y};
    self->seat_->pointer_position_ = position;

    for (auto& cb : self->motion_absolute_callbacks_) {
        cb(position);
    }

    wlr_seat_pointer_notify_motion_absolute(self->seat_->wlr_seat(), event->time_msec, position.x, position.y);
}

void Pointer::on_button(wl_listener* listener, void* data) {
    auto* self = static_cast<Pointer*>(listener->data);
    auto* event = static_cast<wlr_pointer_button_event*>(data);
    bool pressed = event->state == WL_POINTER_BUTTON_STATE_PRESSED;

    for (auto& cb : self->button_callbacks_) {
        cb(event->button, pressed);
    }

    wlr_seat_pointer_notify_button(self->seat_->wlr_seat(), event->time_msec, event->button, event->state);
}

void Pointer::on_axis(wl_listener* listener, void* data) {
    auto* self = static_cast<Pointer*>(listener->data);
    auto* event = static_cast<wlr_pointer_axis_event*>(data);

    for (auto& cb : self->axis_callbacks_) {
        cb(event->horizontal, event->vertical,
           event->horizontal_discrete, event->vertical_discrete);
    }

    wlr_seat_pointer_notify_axis(self->seat_->wlr_seat(), event->time_msec,
                                 event->orientation, event->delta,
                                 event->delta_discrete, event->source);
}

}  // namespace silenwm