#include "silenwm/core/input_method.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

InputMethodManager::InputMethodManager(Compositor* compositor)
    : compositor_(compositor) {
    manager_.reset(wlr_input_method_manager_v1_create(compositor->display()));
    if (!manager_) {
        LOG_ERROR("Failed to create input method manager");
        return;
    }

    new_input_method_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<InputMethodManager*>(listener->data);
        auto* input_method = static_cast<wlr_input_method_v1*>(data);
        for (auto& cb : self->new_input_method_callbacks_) {
            cb(input_method);
        }
    });
    new_input_method_listener_.add(&manager_->events.new_input_method);

    new_popup_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<InputMethodManager*>(listener->data);
        auto* popup = static_cast<wlr_input_popup_surface_v1*>(data);
        for (auto& cb : self->new_popup_callbacks_) {
            cb(popup);
        }
    });
    new_popup_listener_.add(&manager_->events.new_popup);
}

InputMethodManager::~InputMethodManager() = default;

}  // namespace silenwm