#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include <functional>

struct wlr_xwayland;
struct wlr_xwayland_surface;

namespace silenwm {

class Compositor;
class Window;

class Xwayland {
public:
    Xwayland(Compositor* compositor);
    ~Xwayland();

    Xwayland(const Xwayland&) = delete;
    Xwayland& operator=(const Xwayland&) = delete;

    // Getters
    wlr_xwayland* wlr_xwayland() const { return xwayland_.get(); }
    const char* display_name() const { return display_name_.c_str(); }
    bool running() const { return running_; }

    // Start/stop
    bool start();
    void stop();

    // Events
    using SurfaceCallback = std::function<void(wlr_xwayland_surface*)>;
    void on_new_surface(SurfaceCallback cb) { new_surface_callbacks_.push_back(std::move(cb)); }
    void on_ready(std::function<void()> cb) { ready_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    UniqueWlrXwayland xwayland_;

    std::string display_name_;
    bool running_ = false;

    std::vector<SurfaceCallback> new_surface_callbacks_;
    std::vector<std::function<void()>> ready_callbacks_;

    Listener new_surface_listener_;
    Listener ready_listener_;

    static void on_new_surface(wl_listener* listener, void* data);
    static void on_ready(wl_listener* listener, void* data);
};

}  // namespace silenwm