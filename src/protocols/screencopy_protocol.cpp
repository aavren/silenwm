#include "silenwm/core/screencopy.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

ScreencopyManager::ScreencopyManager(Compositor* compositor)
    : compositor_(compositor) {
    manager_.reset(wlr_screencopy_manager_v1_create(compositor->display()));
    if (!manager_) {
        LOG_ERROR("Failed to create screencopy manager");
        return;
    }
}

ScreencopyManager::~ScreencopyManager() = default;

}  // namespace silenwm