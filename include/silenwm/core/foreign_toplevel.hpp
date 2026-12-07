#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include <functional>

struct wlr_foreign_toplevel_manager_v1;
struct wlr_foreign_toplevel_handle_v1;

namespace silenwm {

class Compositor;
class Window;

class ForeignToplevelManager {
public:
    ForeignToplevelManager(Compositor* compositor);
    ~ForeignToplevelManager();

    ForeignToplevelManager(const ForeignToplevelManager&) = delete;
    ForeignToplevelManager& operator=(const ForeignToplevelManager&) = delete;

    // Getters
    wlr_foreign_toplevel_manager_v1* wlr_manager() const { return manager_.get(); }

    // Handle management
    void add_toplevel(Window* window);
    void remove_toplevel(Window* window);
    void update_toplevel_title(Window* window);
    void update_toplevel_app_id(Window* window);
    void update_toplevel_state(Window* window);

    // Events
    using HandleCallback = std::function<void(wlr_foreign_toplevel_handle_v1*)>;
    void on_new_toplevel(HandleCallback cb) { new_toplevel_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    UniqueWlrForeignToplevelManager manager_;

    std::vector<HandleCallback> new_toplevel_callbacks_;

    Listener new_toplevel_listener_;

    static void on_new_toplevel(wl_listener* listener, void* data);
};

}  // namespace silenwm