#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include <functional>

struct wlr_pointer_constraints_v1;
struct wlr_pointer_constraint_v1;

namespace silenwm {

class Compositor;
class Window;

class PointerConstraints {
public:
    PointerConstraints(Compositor* compositor);
    ~PointerConstraints();

    PointerConstraints(const PointerConstraints&) = delete;
    PointerConstraints& operator=(const PointerConstraints&) = delete;

    // Getters
    wlr_pointer_constraints_v1* wlr_manager() const { return manager_.get(); }

    // Events
    using ConstraintCallback = std::function<void(wlr_pointer_constraint_v1*)>;
    void on_new_constraint(ConstraintCallback cb) { new_constraint_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    UniqueWlrPointerConstraints manager_;

    std::vector<ConstraintCallback> new_constraint_callbacks_;

    Listener new_constraint_listener_;

    static void on_new_constraint(wl_listener* listener, void* data);
};

}  // namespace silenwm