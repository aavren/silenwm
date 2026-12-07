#include "silenwm/core/xdg_decoration.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/common/logging.hpp"
#include <wayland-server-core.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>

namespace silenwm {

XdgDecorationManager::XdgDecorationManager(Compositor* compositor)
    : compositor_(compositor) {
    manager_.reset(wlr_xdg_decoration_manager_v1_create(compositor_->display()));
    if (!manager_) {
        LOG_ERROR("Failed to create xdg decoration manager");
        return;
    }

    // Set default mode to server-side decorations
    wlr_xdg_decoration_manager_v1_set_default_mode(manager_.get(), WLR_XDG_DECORATION_V1_MODE_SERVER_SIDE);

    LOG_INFO("Created xdg decoration manager");
}

XdgDecorationManager::~XdgDecorationManager() = default;

}  // namespace silenwm