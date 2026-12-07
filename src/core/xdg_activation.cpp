#include "silenwm/core/xdg_activation.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/common/logging.hpp"
#include <wayland-server-core.h>
#include <wlr/types/wlr_xdg_activation_v1.h>

namespace silenwm {

XdgActivationManager::XdgActivationManager(Compositor* compositor)
    : compositor_(compositor) {
    activation_.reset(wlr_xdg_activation_v1_create(compositor_->display()));
    if (!activation_) {
        LOG_ERROR("Failed to create xdg activation");
        return;
    }

    LOG_INFO("Created xdg activation");
}

XdgActivationManager::~XdgActivationManager() = default;

}  // namespace silenwm