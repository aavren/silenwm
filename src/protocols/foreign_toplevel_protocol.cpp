#include "silenwm/core/foreign_toplevel.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

ForeignToplevelManager::ForeignToplevelManager(Compositor* compositor)
    : compositor_(compositor) {
    manager_.reset(wlr_foreign_toplevel_manager_v1_create(compositor->display()));
    if (!manager_) {
        LOG_ERROR("Failed to create foreign toplevel manager");
        return;
    }

    new_toplevel_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<ForeignToplevelManager*>(listener->data);
        auto* handle = static_cast<wlr_foreign_toplevel_handle_v1*>(data);
        for (auto& cb : self->new_toplevel_callbacks_) {
            cb(handle);
        }
    });
    new_toplevel_listener_.add(&manager_->events.new_toplevel);
}

ForeignToplevelManager::~ForeignToplevelManager() = default;

void ForeignToplevelManager::add_toplevel(Window* window) {
    // Add toplevel to manager
}

void ForeignToplevelManager::remove_toplevel(Window* window) {
    // Remove toplevel from manager
}

void ForeignToplevelManager::update_toplevel_title(Window* window) {
    // Update title
}

void ForeignToplevelManager::update_toplevel_app_id(Window* window) {
    // Update app_id
}

void ForeignToplevelManager::update_toplevel_state(Window* window) {
    // Update state
}

}  // namespace silenwm