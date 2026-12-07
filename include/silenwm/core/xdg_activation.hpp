#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include <functional>

struct wlr_xdg_activation_v1;
struct wlr_xdg_activation_token_v1;

namespace silenwm {

class Compositor;
class Window;

class XdgActivationManager {
public:
    XdgActivationManager(Compositor* compositor);
    ~XdgActivationManager();

    XdgActivationManager(const XdgActivationManager&) = delete;
    XdgActivationManager& operator=(const XdgActivationManager&) = delete;

    // Getters
    wlr_xdg_activation_v1* wlr_manager() const { return manager_.get(); }

    // Events
    using TokenCallback = std::function<void(wlr_xdg_activation_token_v1*)>;
    void on_new_token(TokenCallback cb) { new_token_callbacks_.push_back(std::move(cb)); }

    using ActivationCallback = std::function<void(wlr_xdg_activation_token_v1*, Window*)>;
    void on_request_activation(ActivationCallback cb) { request_activation_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    UniqueWlrXdgActivation manager_;

    std::vector<TokenCallback> new_token_callbacks_;
    std::vector<ActivationCallback> request_activation_callbacks_;

    Listener new_token_listener_;
    Listener request_activation_listener_;

    static void on_new_token(wl_listener* listener, void* data);
    static void on_request_activation(wl_listener* listener, void* data);
};

}  // namespace silenwm