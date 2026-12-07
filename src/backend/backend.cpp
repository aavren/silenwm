#include "silenwm/backend/backend.hpp"
#include "silenwm/backend/drm_backend.hpp"
#include "silenwm/backend/wayland_backend.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

BackendManager::BackendManager(Compositor* compositor)
    : compositor_(compositor) {}

BackendManager::~BackendManager() = default;

bool BackendManager::create_backend(const BackendOptions& options) {
    switch (options.type) {
        case BackendType::DRM:
            backend_ = std::make_unique<DrmBackend>(compositor_, options);
            break;
        case BackendType::Wayland:
            backend_ = std::make_unique<WaylandBackend>(compositor_, options);
            break;
        case BackendType::Auto:
        default:
            // Try DRM first, then Wayland
            backend_ = std::make_unique<DrmBackend>(compositor_, options);
            if (!backend_->start()) {
                backend_ = std::make_unique<WaylandBackend>(compositor_, options);
            }
            break;
    }

    if (backend_ && backend_->start()) {
        return true;
    }

    backend_.reset();
    return false;
}

}  // namespace silenwm