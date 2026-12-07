#pragma once

#include "silenwm/backend/backend.hpp"
#include <string>

struct wlr_wayland_backend;

namespace silenwm {

class WaylandBackend : public Backend {
public:
    WaylandBackend(Compositor* compositor, const BackendOptions& options);
    ~WaylandBackend() override;

    WaylandBackend(const WaylandBackend&) = delete;
    WaylandBackend& operator=(const WaylandBackend&) = delete;

    BackendType type() const override { return BackendType::Wayland; }

    bool start() override;
    void stop() override;

    wlr_renderer* create_renderer() override;
    wlr_allocator* create_allocator() override;

private:
    std::string wayland_display_;
    wlr_renderer* renderer_ = nullptr;
    wlr_allocator* allocator_ = nullptr;
};

}  // namespace silenwm