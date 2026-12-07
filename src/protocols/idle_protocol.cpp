#include "silenwm/core/idle.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

IdleManager::IdleManager(Compositor* compositor)
    : compositor_(compositor) {
    idle_.reset(wlr_idle_create(compositor->display()));
    if (!idle_) {
        LOG_ERROR("Failed to create idle manager");
        return;
    }

    new_inhibitor_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<IdleManager*>(listener->data);
        auto* inhibitor = static_cast<wlr_idle_inhibitor_v1*>(data);
        self->inhibitors_.push_back(inhibitor);
        for (auto& cb : self->new_inhibitor_callbacks_) {
            cb(inhibitor);
        }
    });
    new_inhibitor_listener_.add(&idle_->events.new_inhibitor);
}

IdleManager::~IdleManager() = default;

void IdleManager::add_inhibitor(wlr_idle_inhibitor_v1* inhibitor) {
    inhibitors_.push_back(inhibitor);
}

void IdleManager::remove_inhibitor(wlr_idle_inhibitor_v1* inhibitor) {
    auto it = std::find(inhibitors_.begin(), inhibitors_.end(), inhibitor);
    if (it != inhibitors_.end()) {
        inhibitors_.erase(it);
        for (auto& cb : inhibitor_destroyed_callbacks_) {
            cb(inhibitor);
        }
    }
}

}  // namespace silenwm