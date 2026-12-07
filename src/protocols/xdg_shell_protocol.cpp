#include "silenwm/core/xdg_shell.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

XdgShell::XdgShell(Compositor* compositor)
    : compositor_(compositor) {
    xdg_shell_.reset(wlr_xdg_shell_create(compositor->display(), XDG_SHELL_VERSION));
    if (!xdg_shell_) {
        LOG_ERROR("Failed to create XDG shell");
        return;
    }

    new_toplevel_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<XdgShell*>(listener->data);
        auto* toplevel = static_cast<wlr_xdg_toplevel*>(data);
        // Window creation handled by compositor
    });
    new_toplevel_listener_.add(&xdg_shell_->events.new_toplevel);

    new_popup_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<XdgShell*>(listener->data);
        auto* popup = static_cast<wlr_xdg_popup*>(data);
        for (auto& cb : self->new_popup_callbacks_) {
            cb(popup);
        }
    });
    new_popup_listener_.add(&xdg_shell_->events.new_popup);
}

XdgShell::~XdgShell() = default;

}  // namespace silenwm