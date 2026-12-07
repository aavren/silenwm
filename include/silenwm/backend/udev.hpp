#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include <functional>
#include <string>

struct udev;
struct udev_device;
struct udev_monitor;

namespace silenwm {

class Udev {
public:
    Udev();
    ~Udev();

    Udev(const Udev&) = delete;
    Udev& operator=(const Udev&) = delete;

    // Udev context
    udev* udev_context() const { return udev_.get(); }

    // Device enumeration
    std::vector<udev_device*> enumerate_devices(const char* subsystem = nullptr);
    udev_device* device_from_syspath(const char* syspath);
    udev_device* device_from_devnum(char type, dev_t devnum);

    // Monitor
    bool start_monitor(const char* subsystem = nullptr);
    void stop_monitor();

    // Events
    using DeviceCallback = std::function<void(udev_device* device, const char* action)>;
    void on_device_event(DeviceCallback cb) { device_callbacks_.push_back(std::move(cb)); }

private:
    struct udev* udev_ = nullptr;
    struct udev_monitor* monitor_ = nullptr;
    int monitor_fd_ = -1;

    std::vector<DeviceCallback> device_callbacks_;

    // wl_event_loop integration would go here
};

}  // namespace silenwm