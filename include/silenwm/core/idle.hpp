#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include <functional>

struct wlr_idle;
struct wlr_idle_inhibitor_v1;

namespace silenwm {

class Compositor;
class Window;

class IdleManager {
public:
    IdleManager(Compositor* compositor);
    ~IdleManager();

    IdleManager(const IdleManager&) = delete;
    IdleManager& operator=(const IdleManager&) = delete;

    // Getters
    wlr_idle* wlr_idle() const { return idle_.get(); }

    // Inhibitors
    void add_inhibitor(wlr_idle_inhibitor_v1* inhibitor);
    void remove_inhibitor(wlr_idle_inhibitor_v1* inhibitor);
    bool has_inhibitors() const { return !inhibitors_.empty(); }

    // Events
    using InhibitorCallback = std::function<void(wlr_idle_inhibitor_v1*)>;
    void on_new_inhibitor(InhibitorCallback cb) { new_inhibitor_callbacks_.push_back(std::move(cb)); }
    void on_inhibitor_destroyed(InhibitorCallback cb) { inhibitor_destroyed_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    UniqueWlrIdle idle_;

    std::vector<wlr_idle_inhibitor_v1*> inhibitors_;

    std::vector<InhibitorCallback> new_inhibitor_callbacks_;
    std::vector<InhibitorCallback> inhibitor_destroyed_callbacks_;

    Listener new_inhibitor_listener_;

    static void on_new_inhibitor(wl_listener* listener, void* data);
};

}  // namespace silenwm