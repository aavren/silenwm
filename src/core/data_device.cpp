#include "silenwm/core/data_device.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/common/logging.hpp"
#include <wayland-server-core.h>
#include <wlr/types/wlr_data_device.h>

namespace silenwm {

DataDevice::DataDevice(Compositor* compositor)
    : compositor_(compositor) {
    data_device_manager_.reset(wlr_data_device_manager_create(compositor_->display()));
    if (!data_device_manager_) {
        LOG_ERROR("Failed to create data device manager");
        return;
    }

    LOG_INFO("Created data device manager");
}

DataDevice::~DataDevice() = default;

}  // namespace silenwm