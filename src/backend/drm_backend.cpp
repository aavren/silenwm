#include "silenwm/backend/drm_backend.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

DrmBackend::DrmBackend(Compositor* compositor, const BackendOptions& options)
    : Backend(compositor, options) {
    drm_device_ = options.drm_device.empty() ? "/dev/dri/card0" : options.drm_device;
}

DrmBackend::~DrmBackend() = default;

bool DrmBackend::start() {
    LOG_INFO("Starting DRM backend on {}", drm_device_);

    backend_.reset(wlr_backend_autocreate(compositor_->display(), nullptr));
    if (!backend_) {
        LOG_ERROR("Failed to create DRM backend");
        return false;
    }

    // Check if it's actually a DRM backend
    if (wlr_backend_is_drm(backend_.get())) {
        LOG_INFO("DRM backend started successfully");
        return true;
    }

    LOG_WARN("Created backend is not DRM, falling back");
    return false;
}

void DrmBackend::stop() {
    if (backend_) {
        wlr_backend_destroy(backend_.release());
    }
}

wlr_renderer* DrmBackend::create_renderer() {
    return wlr_renderer_autocreate(backend_.get());
}

wlr_allocator* DrmBackend::create_allocator() {
    return wlr_allocator_autocreate(backend_.get(), renderer_);
}

}  // namespace silenwm