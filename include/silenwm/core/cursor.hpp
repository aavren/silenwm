#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include "silenwm/common/math.hpp"
#include <string>

struct wlr_cursor;
struct wlr_xcursor_manager;

namespace silenwm {

class Compositor;

class Cursor {
public:
    Cursor(Compositor* compositor);
    ~Cursor();

    Cursor(const Cursor&) = delete;
    Cursor& operator=(const Cursor&) = delete;

    // Getters
    wlr_cursor* wlr_cursor() const { return cursor_.get(); }
    const PointF& position() const { return position_; }

    // Movement
    void move(const PointF& position);
    void move_relative(const PointF& delta);
    void warp(const PointF& position);
    void warp_absolute(double x, double y, uint32_t width, uint32_t height);

    // Image
    void set_image(const std::string& name);
    void set_surface(wlr_surface* surface, int32_t hotspot_x, int32_t hotspot_y);

    // Constraints
    void set_constraint(struct wlr_pointer_constraint_v1* constraint);
    void clear_constraint();

    // Events
    using MotionCallback = std::function<void(const PointF& position, const PointF& delta)>;
    void on_motion(MotionCallback cb) { motion_callback_ = std::move(cb); }

    using MotionAbsoluteCallback = std::function<void(const PointF& position)>;
    void on_motion_absolute(MotionAbsoluteCallback cb) { motion_absolute_callback_ = std::move(cb); }

private:
    Compositor* compositor_;
    UniqueWlrCursor cursor_;
    struct wlr_xcursor_manager* xcursor_manager_ = nullptr;

    PointF position_{0, 0};
    struct wlr_pointer_constraint_v1* constraint_ = nullptr;

    MotionCallback motion_callback_;
    MotionAbsoluteCallback motion_absolute_callback_;

    Listener motion_listener_;
    Listener motion_absolute_listener_;

    static void on_motion(wl_listener* listener, void* data);
    static void on_motion_absolute(wl_listener* listener, void* data);
};

}  // namespace silenwm