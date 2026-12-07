#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include <functional>

struct wlr_xdg_decoration_manager_v1;
struct wlr_xdg_toplevel_decoration_v1;

namespace silenwm {

class Compositor;
class Window;

enum class DecorationMode {
    ClientSide,
    ServerSide,
};

class XdgDecorationManager {
public:
    XdgDecorationManager(Compositor* compositor);
    ~XdgDecorationManager();

    XdgDecorationManager(const XdgDecorationManager&) = delete;
    XdgDecorationManager& operator=(const XdgDecorationManager&) = delete;

    // Getters
    wlr_xdg_decoration_manager_v1* wlr_manager() const { return manager_.get(); }

    // Decoration mode
    void set_default_mode(DecorationMode mode) { default_mode_ = mode; }
    DecorationMode default_mode() const { return default_mode_; }

    // Events
    using DecorationCallback = std::function<void(wlr_xdg_toplevel_decoration_v1*)>;
    void on_new_decoration(DecorationCallback cb) { new_decoration_callbacks_.push_back(std::move(cb)); }

    using ModeCallback = std::function<void(wlr_xdg_toplevel_decoration_v1*, DecorationMode)>;
    void on_mode_request(ModeCallback cb) { mode_request_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    UniqueWlrXdgDecorationManager manager_;

    DecorationMode default_mode_ = DecorationMode::ServerSide;

    std::vector<DecorationCallback> new_decoration_callbacks_;
    std::vector<ModeCallback> mode_request_callbacks_;

    Listener new_decoration_listener_;
    Listener request_mode_listener_;

    static void on_new_decoration(wl_listener* listener, void* data);
    static void on_request_mode(wl_listener* listener, void* data);
};

}  // namespace silenwm