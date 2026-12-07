#pragma once

#include "silenwm/backend/backend.hpp"
#include <string>

struct wlr_drm_backend;

namespace silenwm {

class DrmBackend : public Backend {
public:
    DrmBackend(Compositor* compositor, const BackendOptions& options);
    ~DrmBackend() override;

    DrmBackend(const DrmBackend&) = delete;
    DrmBackend& operator=(const DrmBackend&) = delete;

    BackendType type() const override { return BackendType::DRM; }

    bool start() override;
    void stop() override;

    wlr_renderer* create_renderer() override;
    wlr_allocator* create_allocator() override;

private:
    std::string drm_device_;
    wlr_renderer* renderer_ = nullptr;
    wlr_allocator* allocator_ = nullptr;
};

}  // namespace silenwm