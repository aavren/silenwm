#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include <functional>
#include <string>

struct wlr_data_device_manager;
struct wlr_data_device;
struct wlr_data_source;
struct wlr_seat_client;
struct wlr_drag;

namespace silenwm {

class Compositor;
class Seat;

class DataDeviceManager {
public:
    DataDeviceManager(Compositor* compositor);
    ~DataDeviceManager();

    DataDeviceManager(const DataDeviceManager&) = delete;
    DataDeviceManager& operator=(const DataDeviceManager&) = delete;

    // Getters
    wlr_data_device_manager* wlr_data_device_manager() const { return manager_.get(); }

    // Clipboard
    void set_selection(wlr_data_source* source, wlr_seat_client* client);
    void set_primary_selection(wlr_data_source* source, wlr_seat_client* client);

    // Drag and drop
    void start_drag(wlr_drag* drag);

    // Events
    using DataSourceCallback = std::function<void(wlr_data_source* source)>;
    void on_new_data_source(DataSourceCallback cb) { new_data_source_callbacks_.push_back(std::move(cb)); }

    using SelectionCallback = std::function<void(wlr_data_source* source)>;
    void on_selection(SelectionCallback cb) { selection_callbacks_.push_back(std::move(cb)); }

    using PrimarySelectionCallback = std::function<void(wlr_data_source* source)>;
    void on_primary_selection(PrimarySelectionCallback cb) { primary_selection_callbacks_.push_back(std::move(cb)); }

    using DragCallback = std::function<void(wlr_drag* drag)>;
    void on_drag(DragCallback cb) { drag_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    UniqueWlrDataDeviceManager manager_;

    std::vector<DataSourceCallback> new_data_source_callbacks_;
    std::vector<SelectionCallback> selection_callbacks_;
    std::vector<PrimarySelectionCallback> primary_selection_callbacks_;
    std::vector<DragCallback> drag_callbacks_;

    Listener new_data_source_listener_;
    Listener request_set_selection_listener_;
    Listener request_set_primary_selection_listener_;
    Listener start_drag_listener_;

    static void on_new_data_source(wl_listener* listener, void* data);
    static void on_request_set_selection(wl_listener* listener, void* data);
    static void on_request_set_primary_selection(wl_listener* listener, void* data);
    static void on_start_drag(wl_listener* listener, void* data);
};

}  // namespace silenwm