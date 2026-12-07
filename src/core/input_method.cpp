#include "silenwm/core/input_method.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/common/logging.hpp"
#include <wayland-server-core.h>
#include <wlr/types/wlr_input_method_v2.h>

namespace silenwm {

InputMethodManager::InputMethodManager(Compositor* compositor)
    : compositor_(compositor) {
    manager_.reset(wlr_input_method_manager_v2_create(compositor_->display()));
    if (!manager_) {
        LOG_ERROR("Failed to create input method manager");
        return;
    }

    LOG_INFO("Created input method manager");
}

InputMethodManager::~InputMethodManager() = default;

}  // namespace silenwm