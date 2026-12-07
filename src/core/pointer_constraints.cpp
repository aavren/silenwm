#include "silenwm/core/pointer_constraints.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/common/logging.hpp"
#include <wayland-server-core.h>
#include <wlr/types/wlr_pointer_constraints_v1.h>

namespace silenwm {

PointerConstraints::PointerConstraints(Compositor* compositor)
    : compositor_(compositor) {
    constraints_.reset(wlr_pointer_constraints_v1_create(compositor_->display()));
    if (!constraints_) {
        LOG_ERROR("Failed to create pointer constraints");
        return;
    }

    LOG_INFO("Created pointer constraints");
}

PointerConstraints::~PointerConstraints() = default;

}  // namespace silenwm