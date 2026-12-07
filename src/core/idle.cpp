#include "silenwm/core/idle.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/common/logging.hpp"
#include <wayland-server-core.h>
#include <wlr/types/wlr_idle.h>

namespace silenwm {

IdleManager::IdleManager(Compositor* compositor)
    : compositor_(compositor) {
    idle_.reset(wlr_idle_create(compositor_->display()));
    if (!idle_) {
        LOG_ERROR("Failed to create idle manager");
        return;
    }

    LOG_INFO("Created idle manager");
}

IdleManager::~IdleManager() = default;

void IdleManager::set_idle_timeout(int timeout_ms) {
    // Implementation would set idle timeout
}

void IdleManager::notify_activity() {
    wlr_idle_notify_activity(idle_.get(), compositor_->seat());
}

}  // namespace silenwm