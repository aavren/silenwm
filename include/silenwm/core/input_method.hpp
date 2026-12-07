#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include <functional>

struct wlr_input_method_manager_v1;
struct wlr_input_method_v1;
struct wlr_input_popup_surface_v1;

namespace silenwm {

class Compositor;
class Window;

class InputMethodManager {
public:
    InputMethodManager(Compositor* compositor);
    ~InputMethodManager();

    InputMethodManager(const InputMethodManager&) = delete;
    InputMethodManager& operator=(const InputMethodManager&) = delete;

    // Getters
    wlr_input_method_manager_v1* wlr_manager() const { return manager_.get(); }

    // Events
    using InputMethodCallback = std::function<void(wlr_input_method_v1*)>;
    void on_new_input_method(InputMethodCallback cb) { new_input_method_callbacks_.push_back(std::move(cb)); }

    using PopupCallback = std::function<void(wlr_input_popup_surface_v1*)>;
    void on_new_popup(PopupCallback cb) { new_popup_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    UniqueWlrInputMethodManager manager_;

    std::vector<InputMethodCallback> new_input_method_callbacks_;
    std::vector<PopupCallback> new_popup_callbacks_;

    Listener new_input_method_listener_;
    Listener new_popup_listener_;

    static void on_new_input_method(wl_listener* listener, void* data);
    static void on_new_popup(wl_listener* listener, void* data);
};

}  // namespace silenwm