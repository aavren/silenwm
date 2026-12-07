#include "silenwm/core/foreign_toplevel.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/core/window.hpp"
#include "silenwm/common/logging.hpp"
#include <wayland-server-core.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>

namespace silenwm {

ForeignToplevelManager::ForeignToplevelManager(Compositor* compositor)
    : compositor_(compositor) {
    manager_.reset(wlr_foreign_toplevel_manager_v1_create(compositor_->display()));
    if (!manager_) {
        LOG_ERROR("Failed to create foreign toplevel manager");
        return;
    }

    LOG_INFO("Created foreign toplevel manager");
}

ForeignToplevelManager::~ForeignToplevelManager() = default;

bool ForeignToplevelManager::supports_foreign_toplevel() const {
    return manager_ != nullptr;
}

void ForeignToplevelManager::add_toplevel(Window* window) {
    if (!manager_) return;
    auto* toplevel = wlr_foreign_toplevel_handle_v1_create(manager_.get(), window->toplevel());
    if (toplevel) {
        toplevel->data = window;
        toplevels_[window->id()] = toplevel;
    }
}

void ForeignToplevelManager::remove_toplevel(Window* window) {
    if (!manager_) return;
    auto it = toplevels_.find(window->id());
    if (it != toplevels_.end()) {
        wlr_foreign_toplevel_handle_v1_destroy(it->second);
        toplevels_.erase(it);
    }
}

void ForeignToplevelManager::update_toplevel(Window* window) {
    // Update title, app_id, etc.
}

}  // namespace silenwm