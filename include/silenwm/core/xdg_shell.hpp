#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include <functional>

struct wlr_xdg_shell;
struct wlr_xdg_surface;
struct wlr_xdg_toplevel;
struct wlr_xdg_popup;

namespace silenwm {

class Compositor;
class Window;

class XdgShell {
public:
    XdgShell(Compositor* compositor);
    ~XdgShell();

    XdgShell(const XdgShell&) = delete;
    XdgShell& operator=(const XdgShell&) = delete;

    // Getters
    wlr_xdg_shell* wlr_xdg_shell() const { return xdg_shell_.get(); }

    // Events
    using ToplevelCallback = std::function<void(Window* window)>;
    void on_new_toplevel(ToplevelCallback cb) { new_toplevel_callbacks_.push_back(std::move(cb)); }

    using PopupCallback = std::function<void(wlr_xdg_popup* popup)>;
    void on_new_popup(PopupCallback cb) { new_popup_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    UniqueWlrXdgShell xdg_shell_;

    std::vector<ToplevelCallback> new_toplevel_callbacks_;
    std::vector<PopupCallback> new_popup_callbacks_;

    Listener new_toplevel_listener_;
    Listener new_popup_listener_;

    static void on_new_toplevel(wl_listener* listener, void* data);
    static void on_new_popup(wl_listener* listener, void* data);
};

}  // namespace silenwm