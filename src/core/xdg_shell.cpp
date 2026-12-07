#include "silenwm/core/xdg_shell.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/core/window.hpp"
#include "silenwm/common/logging.hpp"
#include <wayland-server-core.h>
#include <wlr/types/wlr_xdg_shell.h>

namespace silenwm {

XdgShell::XdgShell(Compositor* compositor)
    : compositor_(compositor) {
    xdg_shell_.reset(wlr_xdg_shell_create(compositor_->display(), WLR_XDG_SHELL_VERSION_CURRENT));
    if (!xdg_shell_) {
        LOG_ERROR("Failed to create xdg-shell");
        return;
    }

    new_toplevel_listener_.init([this](wl_listener* listener, void* data) { on_new_toplevel(listener, data); });
    new_toplevel_listener_.add(&xdg_shell_->events.new_toplevel);

    new_popup_listener_.init([this](wl_listener* listener, void* data) { on_new_popup(listener, data); });
    new_popup_listener_.add(&xdg_shell_->events.new_popup);

    LOG_INFO("Created xdg-shell");
}

XdgShell::~XdgShell() = default;

void XdgShell::on_new_toplevel(wl_listener* listener, void* data) {
    auto* self = static_cast<XdgShell*>(listener->data);
    auto* toplevel = static_cast<wlr_xdg_toplevel*>(data);

    // Create window
    auto window = std::make_unique<Window>(self->compositor_, toplevel);
    Window* window_ptr = window.get();
    self->compositor_->add_window(window_ptr);

    // Store window in toplevel user data
    toplevel->data = window_ptr;
}

void XdgShell::on_new_popup(wl_listener* listener, void* data) {
    // Popups are handled automatically by wlr_xdg_shell
}

}  // namespace silenwm