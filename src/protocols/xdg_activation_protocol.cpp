#include "silenwm/core/xdg_activation.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

XdgActivationManager::XdgActivationManager(Compositor* compositor)
    : compositor_(compositor) {
    manager_.reset(wlr_xdg_activation_v1_create(compositor->display()));
    if (!manager_) {
        LOG_ERROR("Failed to create XDG activation manager");
        return;
    }

    new_token_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<XdgActivationManager*>(listener->data);
        auto* token = static_cast<wlr_xdg_activation_token_v1*>(data);
        for (auto& cb : self->new_token_callbacks_) {
            cb(token);
        }
    });
    new_token_listener_.add(&manager_->events.new_token);

    request_activation_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<XdgActivationManager*>(listener->data);
        auto* token = static_cast<wlr_xdg_activation_token_v1*>(data);
        // Find window and activate
        for (auto& cb : self->request_activation_callbacks_) {
            cb(token, nullptr);
        }
    });
    request_activation_listener_.add(&manager_->events.request_activation);
}

XdgActivationManager::~XdgActivationManager() = default;

}  // namespace silenwm