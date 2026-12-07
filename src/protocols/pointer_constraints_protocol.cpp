#include "silenwm/core/pointer_constraints.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

PointerConstraints::PointerConstraints(Compositor* compositor)
    : compositor_(compositor) {
    manager_.reset(wlr_pointer_constraints_v1_create(compositor->display()));
    if (!manager_) {
        LOG_ERROR("Failed to create pointer constraints manager");
        return;
    }

    new_constraint_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<PointerConstraints*>(listener->data);
        auto* constraint = static_cast<wlr_pointer_constraint_v1*>(data);
        for (auto& cb : self->new_constraint_callbacks_) {
            cb(constraint);
        }
    });
    new_constraint_listener_.add(&manager_->events.new_constraint);
}

PointerConstraints::~PointerConstraints() = default;

}  // namespace silenwm