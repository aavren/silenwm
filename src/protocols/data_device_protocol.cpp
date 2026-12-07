#include "silenwm/core/data_device.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

DataDeviceManager::DataDeviceManager(Compositor* compositor)
    : compositor_(compositor) {
    manager_.reset(wlr_data_device_manager_create(compositor->display()));
    if (!manager_) {
        LOG_ERROR("Failed to create data device manager");
        return;
    }

    new_data_source_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<DataDeviceManager*>(listener->data);
        auto* source = static_cast<wlr_data_source*>(data);
        for (auto& cb : self->new_data_source_callbacks_) {
            cb(source);
        }
    });
    new_data_source_listener_.add(&manager_->events.new_data_source);

    request_set_selection_listener_.init([](wl_listener* listener, void* data) {
        // Handle selection request
    });
    request_set_selection_listener_.add(&manager_->events.request_set_selection);

    request_set_primary_selection_listener_.init([](wl_listener* listener, void* data) {
        // Handle primary selection request
    });
    request_set_primary_selection_listener_.add(&manager_->events.request_set_primary_selection);

    start_drag_listener_.init([](wl_listener* listener, void* data) {
        auto* self = static_cast<DataDeviceManager*>(listener->data);
        auto* drag = static_cast<wlr_drag*>(data);
        for (auto& cb : self->drag_callbacks_) {
            cb(drag);
        }
    });
    start_drag_listener_.add(&manager_->events.start_drag);
}

DataDeviceManager::~DataDeviceManager() = default;

void DataDeviceManager::set_selection(wlr_data_source* source, wlr_seat_client* client) {
    wlr_data_device_manager_set_selection(manager_.get(), source, client);
}

void DataDeviceManager::set_primary_selection(wlr_data_source* source, wlr_seat_client* client) {
    // Set primary selection
}

void DataDeviceManager::start_drag(wlr_drag* drag) {
    wlr_data_device_start_drag(drag, nullptr);
}

}  // namespace silenwm