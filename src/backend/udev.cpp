#include "silenwm/backend/udev.hpp"
#include "silenwm/common/logging.hpp"
#include <libudev.h>

namespace silenwm {

Udev::Udev() {
    udev_ = udev_new();
    if (!udev_) {
        LOG_ERROR("Failed to create udev context");
    }
}

Udev::~Udev() {
    if (udev_) {
        udev_unref(udev_);
    }
    if (monitor_) {
        udev_monitor_unref(monitor_);
    }
}

std::vector<udev_device*> Udev::enumerate_devices(const char* subsystem) {
    std::vector<udev_device*> devices;

    struct udev_enumerate* enumerate = udev_enumerate_new(udev_);
    if (subsystem) {
        udev_enumerate_add_match_subsystem(enumerate, subsystem);
    }
    udev_enumerate_scan_devices(enumerate);

    struct udev_list_entry* entry;
    udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(enumerate)) {
        const char* path = udev_list_entry_get_name(entry);
        struct udev_device* device = udev_device_new_from_syspath(udev_, path);
        if (device) {
            devices.push_back(device);
        }
    }

    udev_enumerate_unref(enumerate);
    return devices;
}

udev_device* Udev::device_from_syspath(const char* syspath) {
    return udev_device_new_from_syspath(udev_, syspath);
}

udev_device* Udev::device_from_devnum(char type, dev_t devnum) {
    return udev_device_new_from_devnum(udev_, type, devnum);
}

bool Udev::start_monitor(const char* subsystem) {
    if (monitor_) return true;

    monitor_ = udev_monitor_new_from_netlink(udev_, "udev");
    if (!monitor_) {
        LOG_ERROR("Failed to create udev monitor");
        return false;
    }

    if (subsystem) {
        udev_monitor_filter_add_match_subsystem_devtype(monitor_, subsystem, nullptr);
    }

    if (udev_monitor_enable_receiving(monitor_) < 0) {
        LOG_ERROR("Failed to enable udev monitor");
        udev_monitor_unref(monitor_);
        monitor_ = nullptr;
        return false;
    }

    monitor_fd_ = udev_monitor_get_fd(monitor_);
    return true;
}

void Udev::stop_monitor() {
    if (monitor_) {
        udev_monitor_unref(monitor_);
        monitor_ = nullptr;
        monitor_fd_ = -1;
    }
}

}  // namespace silenwm