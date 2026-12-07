#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include <functional>
#include <string>
#include <memory>

struct wlr_backend;
struct wlr_renderer;
struct wlr_allocator;

namespace silenwm {

class Compositor;

enum class BackendType {
    Auto,
    DRM,
    Wayland,
    X11,
    Headless,
};

struct BackendOptions {
    BackendType type = BackendType::Auto;
    std::string drm_device;      // e.g., "/dev/dri/card0"
    std::string wayland_display; // e.g., "wayland-0"
    bool want_x11 = false;
    bool want_drm = true;
    bool want_wayland = true;
};

class Backend {
public:
    Backend(Compositor* compositor, const BackendOptions& options);
    virtual ~Backend();

    Backend(const Backend&) = delete;
    Backend& operator=(const Backend&) = delete;

    // Backend type
    virtual BackendType type() const = 0;

    // Start/stop
    virtual bool start() = 0;
    virtual void stop() = 0;

    // Get wlroots backend
    wlr_backend* wlr_backend() const { return backend_.get(); }

    // Renderer/allocator (may be created by backend)
    virtual wlr_renderer* create_renderer() = 0;
    virtual wlr_allocator* create_allocator() = 0;

    // Events
    using OutputCallback = std::function<void()>;
    void on_new_output(OutputCallback cb) { new_output_callbacks_.push_back(std::move(cb)); }

    using InputCallback = std::function<void()>;
    void on_new_input(InputCallback cb) { new_input_callbacks_.push_back(std::move(cb)); }

protected:
    Compositor* compositor_;
    BackendOptions options_;
    UniqueWlrBackend backend_;

    std::vector<OutputCallback> new_output_callbacks_;
    std::vector<InputCallback> new_input_callbacks_;
};

class BackendManager {
public:
    BackendManager(Compositor* compositor);
    ~BackendManager();

    BackendManager(const BackendManager&) = delete;
    BackendManager& operator=(const BackendManager&) = delete;

    // Create and start backend
    bool create_backend(const BackendOptions& options);

    // Get current backend
    Backend* backend() const { return backend_.get(); }

    // Backend type
    BackendType current_type() const { return backend_ ? backend_->type() : BackendType::Auto; }

private:
    Compositor* compositor_;
    std::unique_ptr<Backend> backend_;
};

}  // namespace silenwm