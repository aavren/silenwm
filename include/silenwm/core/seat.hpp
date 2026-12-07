#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include "silenwm/common/math.hpp"
#include "silenwm/common/string_utils.hpp"
#include <functional>
#include <vector>
#include <string>

struct wlr_seat;
struct wlr_keyboard;
struct wlr_pointer;
struct wlr_touch;
struct wlr_input_device;
struct xkb_keymap;
struct xkb_state;

namespace silenwm {

class Compositor;
class Keyboard;
class Pointer;
class Window;

class Seat {
public:
    Seat(Compositor* compositor);
    ~Seat();

    Seat(const Seat&) = delete;
    Seat& operator=(const Seat&) = delete;

    // Getters
    wlr_seat* wlr_seat() const { return seat_.get(); }
    Keyboard& keyboard() { return *keyboard_; }
    Pointer& pointer() { return *pointer_; }
    const std::string& name() const { return name_; }

    // Focus management
    void set_keyboard_focus(Window* window);
    void set_pointer_focus(Window* window, const PointF& position);
    Window* keyboard_focus() const { return keyboard_focus_; }
    Window* pointer_focus() const { return pointer_focus_; }

    // Capabilities
    void update_capabilities();

    // Input device handling
    void add_input_device(wlr_input_device* device);
    void remove_input_device(wlr_input_device* device);

    // Keyboard management
    void set_keyboard_keymap(xkb_keymap* keymap);
    xkb_keymap* keymap() const { return keymap_.get(); }
    xkb_state* xkb_state() const { return xkb_state_.get(); }

    // Events
    using KeyCallback = std::function<bool(uint32_t keycode, bool pressed, uint32_t modifiers)>;
    void on_key(KeyCallback cb) { key_callbacks_.push_back(std::move(cb)); }

    using PointerMotionCallback = std::function<void(const PointF& position)>;
    void on_pointer_motion(PointerMotionCallback cb) { pointer_motion_callbacks_.push_back(std::move(cb)); }

    using PointerButtonCallback = std::function<void(uint32_t button, bool pressed)>;
    void on_pointer_button(PointerButtonCallback cb) { pointer_button_callbacks_.push_back(std::move(cb)); }

    using PointerAxisCallback = std::function<void(double horizontal, double vertical)>;
    void on_pointer_axis(PointerAxisCallback cb) { pointer_axis_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    UniqueWlrSeat seat_;
    std::unique_ptr<Keyboard> keyboard_;
    std::unique_ptr<Pointer> pointer_;
    UniqueXkbKeymap keymap_;
    UniqueXkbState xkb_state_;

    std::string name_ = "silenwm";

    Window* keyboard_focus_ = nullptr;
    Window* pointer_focus_ = nullptr;
    PointF pointer_position_{0, 0};

    std::vector<KeyCallback> key_callbacks_;
    std::vector<PointerMotionCallback> pointer_motion_callbacks_;
    std::vector<PointerButtonCallback> pointer_button_callbacks_;
    std::vector<PointerAxisCallback> pointer_axis_callbacks_;

    // Listeners
    Listener request_set_cursor_listener_;
    Listener request_set_selection_listener_;
    Listener start_drag_listener_;

    static void on_request_set_cursor(wl_listener* listener, void* data);
    static void on_request_set_selection(wl_listener* listener, void* data);
    static void on_start_drag(wl_listener* listener, void* data);
};

class Keyboard {
public:
    Keyboard(Seat* seat, wlr_keyboard* wlr_keyboard);
    ~Keyboard();

    Keyboard(const Keyboard&) = delete;
    Keyboard& operator=(const Keyboard&) = delete;

    wlr_keyboard* wlr_keyboard() const { return wlr_keyboard_; }
    const std::string& name() const { return name_; }

    // Key handling
    void handle_key(uint32_t keycode, bool pressed);
    void update_modifiers();
    uint32_t modifiers() const;

    // Repeat
    void set_repeat_rate(int rate, int delay);

    // Keymap
    bool set_keymap(const std::string& layout, const std::string& variant, const std::string& options);

    // Events
    using KeyCallback = std::function<bool(uint32_t keycode, bool pressed, uint32_t modifiers, xkb_keysym_t keysym)>;
    void on_key(KeyCallback cb) { key_callbacks_.push_back(std::move(cb)); }

private:
    Seat* seat_;
    wlr_keyboard* wlr_keyboard_ = nullptr;
    std::string name_;

    std::vector<KeyCallback> key_callbacks_;

    Listener key_listener_;
    Listener modifiers_listener_;
    Listener keymap_listener_;
    Listener repeat_info_listener_;

    static void on_key(wl_listener* listener, void* data);
    static void on_modifiers(wl_listener* listener, void* data);
    static void on_keymap(wl_listener* listener, void* data);
    static void on_repeat_info(wl_listener* listener, void* data);
};

class Pointer {
public:
    Pointer(Seat* seat, wlr_pointer* wlr_pointer);
    ~Pointer();

    Pointer(const Pointer&) = delete;
    Pointer& operator=(const Pointer&) = delete;

    wlr_pointer* wlr_pointer() const { return wlr_pointer_; }
    const std::string& name() const { return name_; }

    // Events
    using MotionCallback = std::function<void(const PointF& position, const PointF& delta)>;
    void on_motion(MotionCallback cb) { motion_callbacks_.push_back(std::move(cb)); }

    using MotionAbsoluteCallback = std::function<void(const PointF& position)>;
    void on_motion_absolute(MotionAbsoluteCallback cb) { motion_absolute_callbacks_.push_back(std::move(cb)); }

    using ButtonCallback = std::function<void(uint32_t button, bool pressed)>;
    void on_button(ButtonCallback cb) { button_callbacks_.push_back(std::move(cb)); }

    using AxisCallback = std::function<void(double horizontal, double vertical, int32_t h_discrete, int32_t v_discrete)>;
    void on_axis(AxisCallback cb) { axis_callbacks_.push_back(std::move(cb)); }

private:
    Seat* seat_;
    wlr_pointer* wlr_pointer_ = nullptr;
    std::string name_;

    std::vector<MotionCallback> motion_callbacks_;
    std::vector<MotionAbsoluteCallback> motion_absolute_callbacks_;
    std::vector<ButtonCallback> button_callbacks_;
    std::vector<AxisCallback> axis_callbacks_;

    Listener motion_listener_;
    Listener motion_absolute_listener_;
    Listener button_listener_;
    Listener axis_listener_;

    static void on_motion(wl_listener* listener, void* data);
    static void on_motion_absolute(wl_listener* listener, void* data);
    static void on_button(wl_listener* listener, void* data);
    static void on_axis(wl_listener* listener, void* data);
};

}  // namespace silenwm