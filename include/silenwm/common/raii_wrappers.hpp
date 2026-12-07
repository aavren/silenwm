#pragma once

#include <wayland-server-core.h>
#include <wayland-client.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_touch.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_xwayland.h>
#include <wlr/types/wlr_idle.h>
#include <wlr/types/wlr_foreign_toplevel_management.h>
#include <wlr/types/wlr_screencopy.h>
#include <wlr/types/wlr_pointer_constraints.h>
#include <wlr/types/wlr_relative_pointer.h>
#include <wlr/types/wlr_input_method.h>
#include <wlr/types/wlr_xdg_decoration.h>
#include <wlr/types/wlr_xdg_activation.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/allocator.h>
#include <wlr/render/drm_format_set.h>
#include <wlr/backend.h>
#include <wlr/backend/drm.h>
#include <wlr/backend/wayland.h>
#include <xkbcommon/xkbcommon.h>
#include <memory>
#include <functional>
#include <vector>

namespace silenwm {

// Generic RAII wrapper for C structs with destroy functions
template<typename T, void(*Destroy)(T*)>
class UniqueWlrPtr {
public:
    UniqueWlrPtr() = default;
    explicit UniqueWlrPtr(T* ptr) : ptr_(ptr) {}
    ~UniqueWlrPtr() { reset(); }

    UniqueWlrPtr(const UniqueWlrPtr&) = delete;
    UniqueWlrPtr& operator=(const UniqueWlrPtr&) = delete;

    UniqueWlrPtr(UniqueWlrPtr&& other) noexcept : ptr_(other.ptr_) { other.ptr_ = nullptr; }
    UniqueWlrPtr& operator=(UniqueWlrPtr&& other) noexcept {
        if (this != &other) {
            reset();
            ptr_ = other.ptr_;
            other.ptr_ = nullptr;
        }
        return *this;
    }

    T* get() const { return ptr_; }
    T* operator->() const { return ptr_; }
    explicit operator bool() const { return ptr_ != nullptr; }

    T* release() { T* p = ptr_; ptr_ = nullptr; return p; }
    void reset(T* ptr = nullptr) {
        if (ptr_) {
            Destroy(ptr_);
        }
        ptr_ = ptr;
    }

private:
    T* ptr_ = nullptr;
};

// Specialized deleters
inline void wl_display_destroy_wrapper(struct wl_display* d) { wl_display_destroy(d); }
inline void wl_event_loop_destroy_wrapper(struct wl_event_loop* l) { wl_event_loop_destroy(l); }
inline void wl_listener_destroy_wrapper(struct wl_listener* l) { wl_list_remove(&l->link); }
inline void wlr_backend_destroy_wrapper(struct wlr_backend* b) { wlr_backend_destroy(b); }
inline void wlr_renderer_destroy_wrapper(struct wlr_renderer* r) { wlr_renderer_destroy(r); }
inline void wlr_allocator_destroy_wrapper(struct wlr_allocator* a) { wlr_allocator_destroy(a); }
inline void wlr_output_layout_destroy_wrapper(struct wlr_output_layout* l) { wlr_output_layout_destroy(l); }
inline void wlr_scene_destroy_wrapper(struct wlr_scene* s) { wlr_scene_destroy(s); }
inline void wlr_seat_destroy_wrapper(struct wlr_seat* s) { wlr_seat_destroy(s); }
inline void wlr_keyboard_destroy_wrapper(struct wlr_keyboard* k) { wlr_keyboard_destroy(k); }
inline void wlr_pointer_destroy_wrapper(struct wlr_pointer* p) { wlr_pointer_destroy(p); }
inline void wlr_touch_destroy_wrapper(struct wlr_touch* t) { wlr_touch_destroy(t); }
inline void wlr_cursor_destroy_wrapper(struct wlr_cursor* c) { wlr_cursor_destroy(c); }
inline void wlr_xdg_shell_destroy_wrapper(struct wlr_xdg_shell* s) { wlr_xdg_shell_destroy(s); }
inline void wlr_layer_shell_destroy_wrapper(struct wlr_layer_shell_v1* s) { wlr_layer_shell_v1_destroy(s); }
inline void wlr_data_device_manager_destroy_wrapper(struct wlr_data_device_manager* m) { wlr_data_device_manager_destroy(m); }
inline void wlr_xwayland_destroy_wrapper(struct wlr_xwayland* x) { wlr_xwayland_destroy(x); }
inline void wlr_idle_destroy_wrapper(struct wlr_idle* i) { wlr_idle_destroy(i); }
inline void wlr_foreign_toplevel_manager_destroy_wrapper(struct wlr_foreign_toplevel_manager* m) { wlr_foreign_toplevel_manager_destroy(m); }
inline void wlr_screencopy_manager_destroy_wrapper(struct wlr_screencopy_manager* m) { wlr_screencopy_manager_destroy(m); }
inline void wlr_pointer_constraints_destroy_wrapper(struct wlr_pointer_constraints* c) { wlr_pointer_constraints_destroy(c); }
inline void wlr_relative_pointer_manager_destroy_wrapper(struct wlr_relative_pointer_manager* m) { wlr_relative_pointer_manager_destroy(m); }
inline void wlr_input_method_manager_destroy_wrapper(struct wlr_input_method_manager* m) { wlr_input_method_manager_destroy(m); }
inline void wlr_xdg_decoration_manager_destroy_wrapper(struct wlr_xdg_decoration_manager_v1* m) { wlr_xdg_decoration_manager_v1_destroy(m); }
inline void wlr_xdg_activation_destroy_wrapper(struct wlr_xdg_activation_v1* a) { wlr_xdg_activation_v1_destroy(a); }
inline void wlr_drm_format_set_destroy_wrapper(struct wlr_drm_format_set* s) { wlr_drm_format_set_destroy(s); }
inline void xkb_context_unref_wrapper(struct xkb_context* c) { xkb_context_unref(c); }
inline void xkb_keymap_unref_wrapper(struct xkb_keymap* k) { xkb_keymap_unref(k); }
inline void xkb_state_unref_wrapper(struct xkb_state* s) { xkb_state_unref(s); }

// Type aliases for common wlroots objects
using UniqueWlDisplay = UniqueWlrPtr<wl_display, wl_display_destroy_wrapper>;
using UniqueWlEventLoop = UniqueWlrPtr<wl_event_loop, wl_event_loop_destroy_wrapper>;
using UniqueWlrBackend = UniqueWlrPtr<wlr_backend, wlr_backend_destroy_wrapper>;
using UniqueWlrRenderer = UniqueWlrPtr<wlr_renderer, wlr_renderer_destroy_wrapper>;
using UniqueWlrAllocator = UniqueWlrPtr<wlr_allocator, wlr_allocator_destroy_wrapper>;
using UniqueWlrOutputLayout = UniqueWlrPtr<wlr_output_layout, wlr_output_layout_destroy_wrapper>;
using UniqueWlrScene = UniqueWlrPtr<wlr_scene, wlr_scene_destroy_wrapper>;
using UniqueWlrSeat = UniqueWlrPtr<wlr_seat, wlr_seat_destroy_wrapper>;
using UniqueWlrKeyboard = UniqueWlrPtr<wlr_keyboard, wlr_keyboard_destroy_wrapper>;
using UniqueWlrPointer = UniqueWlrPtr<wlr_pointer, wlr_pointer_destroy_wrapper>;
using UniqueWlrTouch = UniqueWlrPtr<wlr_touch, wlr_touch_destroy_wrapper>;
using UniqueWlrCursor = UniqueWlrPtr<wlr_cursor, wlr_cursor_destroy_wrapper>;
using UniqueWlrXdgShell = UniqueWlrPtr<wlr_xdg_shell, wlr_xdg_shell_destroy_wrapper>;
using UniqueWlrLayerShell = UniqueWlrPtr<wlr_layer_shell_v1, wlr_layer_shell_destroy_wrapper>;
using UniqueWlrDataDeviceManager = UniqueWlrPtr<wlr_data_device_manager, wlr_data_device_manager_destroy_wrapper>;
using UniqueWlrXwayland = UniqueWlrPtr<wlr_xwayland, wlr_xwayland_destroy_wrapper>;
using UniqueWlrIdle = UniqueWlrPtr<wlr_idle, wlr_idle_destroy_wrapper>;
using UniqueWlrForeignToplevelManager = UniqueWlrPtr<wlr_foreign_toplevel_manager, wlr_foreign_toplevel_manager_destroy_wrapper>;
using UniqueWlrScreencopyManager = UniqueWlrPtr<wlr_screencopy_manager, wlr_screencopy_manager_destroy_wrapper>;
using UniqueWlrPointerConstraints = UniqueWlrPtr<wlr_pointer_constraints, wlr_pointer_constraints_destroy_wrapper>;
using UniqueWlrRelativePointerManager = UniqueWlrPtr<wlr_relative_pointer_manager, wlr_relative_pointer_manager_destroy_wrapper>;
using UniqueWlrInputMethodManager = UniqueWlrPtr<wlr_input_method_manager, wlr_input_method_manager_destroy_wrapper>;
using UniqueWlrXdgDecorationManager = UniqueWlrPtr<wlr_xdg_decoration_manager_v1, wlr_xdg_decoration_manager_destroy_wrapper>;
using UniqueWlrXdgActivation = UniqueWlrPtr<wlr_xdg_activation_v1, wlr_xdg_activation_destroy_wrapper>;
using UniqueWlrDrmFormatSet = UniqueWlrPtr<wlr_drm_format_set, wlr_drm_format_set_destroy_wrapper>;
using UniqueXkbContext = UniqueWlrPtr<xkb_context, xkb_context_unref_wrapper>;
using UniqueXkbKeymap = UniqueWlrPtr<xkb_keymap, xkb_keymap_unref_wrapper>;
using UniqueXkbState = UniqueWlrPtr<xkb_state, xkb_state_unref_wrapper>;

// RAII wrapper for wl_listener with automatic cleanup
class Listener {
public:
    Listener() = default;
    Listener(wl_listener* listener, void (*notify)(wl_listener*, void*)) {
        listener->notify = notify;
    }

    ~Listener() {
        if (listener_.link.next || listener_.link.prev) {
            wl_list_remove(&listener_.link);
        }
    }

    Listener(const Listener&) = delete;
    Listener& operator=(const Listener&) = delete;

    Listener(Listener&& other) noexcept : listener_(other.listener_) {
        other.listener_.link.next = other.listener_.link.prev = nullptr;
    }

    Listener& operator=(Listener&& other) noexcept {
        if (this != &other) {
            if (listener_.link.next || listener_.link.prev) {
                wl_list_remove(&listener_.link);
            }
            listener_ = other.listener_;
            other.listener_.link.next = other.listener_.link.prev = nullptr;
        }
        return *this;
    }

    wl_listener* get() { return &listener_; }
    const wl_listener* get() const { return &listener_; }

    void init(void (*notify)(wl_listener*, void*)) {
        listener_.notify = notify;
    }

    void add(struct wl_signal* signal) {
        wl_signal_add(signal, &listener_);
    }

    void remove() {
        if (listener_.link.next || listener_.link.prev) {
            wl_list_remove(&listener_.link);
        }
    }

private:
    wl_listener listener_{};
};

// Helper to create a listener with a lambda
template<typename T, typename F>
Listener make_listener(F&& f) {
    struct Wrapper {
        static void notify(wl_listener* listener, void* data) {
            auto& self = *static_cast<Wrapper*>(listener);
            self.func(listener, data);
        }
        F func;
    };
    static_assert(sizeof(Wrapper) <= sizeof(wl_listener), "Lambda too large for listener");
    // Note: This is a simplified version. In practice, you'd use a different approach
    // for storing lambdas in listeners. For now, use static functions.
    return Listener();
}

// Signal connection helper
template<typename T>
class SignalConnection {
public:
    SignalConnection() = default;
    SignalConnection(wl_signal* signal, void (*notify)(wl_listener*, void*)) {
        connect(signal, notify);
    }

    ~SignalConnection() { disconnect(); }

    SignalConnection(const SignalConnection&) = delete;
    SignalConnection& operator=(const SignalConnection&) = delete;

    SignalConnection(SignalConnection&& other) noexcept : listener_(std::move(other.listener_)) {}
    SignalConnection& operator=(SignalConnection&& other) noexcept {
        disconnect();
        listener_ = std::move(other.listener_);
        return *this;
    }

    void connect(wl_signal* signal, void (*notify)(wl_listener*, void*)) {
        disconnect();
        listener_.init(notify);
        listener_.add(signal);
    }

    void disconnect() {
        listener_.remove();
    }

    bool connected() const {
        return listener_.get()->link.next || listener_.get()->link.prev;
    }

private:
    Listener listener_;
};

}  // namespace silenwm