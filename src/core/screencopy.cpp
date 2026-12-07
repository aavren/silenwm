#include "silenwm/core/screencopy.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/common/logging.hpp"
#include <wayland-server-core.h>
#include <wlr/types/wlr_screencopy_v1.h>

namespace silenwm {

ScreencopyManager::ScreencopyManager(Compositor* compositor)
    : compositor_(compositor) {
    manager_.reset(wlr_screencopy_manager_v1_create(compositor_->display()));
    if (!manager_) {
        LOG_ERROR("Failed to create screencopy manager");
        return;
    }

    LOG_INFO("Created screencopy manager");
}

ScreencopyManager::~ScreencopyManager() = default;

}  // namespace silenwm