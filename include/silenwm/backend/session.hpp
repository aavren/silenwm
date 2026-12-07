#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include <functional>

struct wlr_session;

namespace silenwm {

class Session {
public:
    Session();
    ~Session();

    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Session management
    bool open(const char* seat = "seat0");
    void close();

    // Getters
    wlr_session* wlr_session() const { return session_.get(); }
    bool active() const { return active_; }
    int vt() const { return vt_; }

    // VT switching
    bool change_vt(int vt);
    int current_vt() const { return vt_; }

    // Device management
    int open_device(const char* path);
    void close_device(int fd);

    // Events
    using ActiveCallback = std::function<void(bool active)>;
    void on_active_changed(ActiveCallback cb) { active_callbacks_.push_back(std::move(cb)); }

    using VtCallback = std::function<void(int vt)>;
    void on_vt_changed(VtCallback cb) { vt_callbacks_.push_back(std::move(cb)); }

    using DeviceCallback = std::function<void(const char* path, int fd)>;
    void on_device_added(DeviceCallback cb) { device_added_callbacks_.push_back(std::move(cb)); }
    void on_device_removed(DeviceCallback cb) { device_removed_callbacks_.push_back(std::move(cb)); }

private:
    UniqueWlrSession session_;

    bool active_ = false;
    int vt_ = 0;

    std::vector<ActiveCallback> active_callbacks_;
    std::vector<VtCallback> vt_callbacks_;
    std::vector<DeviceCallback> device_added_callbacks_;
    std::vector<DeviceCallback> device_removed_callbacks_;

    Listener active_listener_;
    Listener vt_listener_;
    Listener device_listener_;

    static void on_active(wl_listener* listener, void* data);
    static void on_vt(wl_listener* listener, void* data);
    static void on_device(wl_listener* listener, void* data);
};

}  // namespace silenwm