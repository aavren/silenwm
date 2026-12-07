#include "silenwm/core/xdg_decoration.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

XdgDecorationManager::XdgDecorationManager(Compositor* compositor)
    : compositor_(compositor) {
    manager_.reset(wlr_xdg_decoration_manager_v1_create(compositor->display()));
    if (!manager_) {
        LOG_ERROR("Failed to create XDG decoration manager");
        return;
    }

    new_decoration_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<XdgDecorationManager*>(listener->data);
        auto* decoration = static_cast<wlr_xdg_toplevel_decoration_v1*>(data);
        for (auto& cb : self->new_decoration_callbacks_) {
            cb(decoration);
        }
    });
    new_decoration_listener_.add(&manager_->events.new_decoration);

    request_mode_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<XdgDecorationManager*>(listener->data);
        auto* decoration = static_cast<wlr_xdg_toplevel_decoration_v1*>(data);
        // Default to server-side decorations
        wlr_xdg_toplevel_decoration_v1_set_mode(decoration, WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
        for (auto& cb : self->mode_request_callbacks_) {
            cb(decoration, DecorationMode::ServerSide);
        }
    });
    request_mode_listener_.add(&manager_->events.request_mode);
}

XdgDecorationManager::~XdgDecorationManager() = default;

}  // namespace silenwm