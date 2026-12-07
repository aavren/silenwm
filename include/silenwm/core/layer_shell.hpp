#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include "silenwm/common/math.hpp"
#include <functional>
#include <string>

struct wlr_layer_shell_v1;
struct wlr_layer_surface_v1;
struct wlr_output;

namespace silenwm {

class Compositor;
class Output;
class Window;

enum class LayerShellLayer {
    Background = 0,
    Bottom = 1,
    Top = 2,
    Overlay = 3,
};

struct LayerSurfaceConfig {
    LayerShellLayer layer = LayerShellLayer::Top;
    uint32_t anchor = 0;  // wlr_layer_surface_v1_anchor
    int32_t exclusive_zone = -1;
    Size desired_size = {0, 0};
    int32_t margin_top = 0;
    int32_t margin_right = 0;
    int32_t margin_bottom = 0;
    int32_t margin_left = 0;
    std::string namespace_;
};

class LayerSurface {
public:
    LayerSurface(Compositor* compositor, wlr_layer_surface_v1* layer_surface);
    ~LayerSurface();

    LayerSurface(const LayerSurface&) = delete;
    LayerSurface& operator=(const LayerSurface&) = delete;

    // Getters
    wlr_layer_surface_v1* wlr_layer_surface() const { return layer_surface_; }
    Output* output() const { return output_; }
    LayerShellLayer layer() const { return static_cast<LayerShellLayer>(current_layer_); }
    const LayerSurfaceConfig& config() const { return config_; }
    const Rect& geometry() const { return geometry_; }
    bool mapped() const { return mapped_; }

    // Configuration
    void configure(const LayerSurfaceConfig& config);
    void set_geometry(const Rect& geom);

    // Layer management
    void set_layer(LayerShellLayer layer);
    void set_anchor(uint32_t anchor);
    void set_exclusive_zone(int32_t zone);
    void set_size(const Size& size);
    void set_margins(int32_t top, int32_t right, int32_t bottom, int32_t left);

    // Events
    using MapCallback = std::function<void()>;
    void on_map(MapCallback cb) { map_callbacks_.push_back(std::move(cb)); }

    using UnmapCallback = std::function<void()>;
    void on_unmap(UnmapCallback cb) { unmap_callbacks_.push_back(std::move(cb)); }

    using DestroyCallback = std::function<void()>;
    void on_destroy(DestroyCallback cb) { destroy_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    wlr_layer_surface_v1* layer_surface_ = nullptr;
    Output* output_ = nullptr;

    uint32_t current_layer_ = 2;  // Top
    uint32_t pending_layer_ = 2;
    LayerSurfaceConfig config_;
    Rect geometry_;
    bool mapped_ = false;

    std::vector<MapCallback> map_callbacks_;
    std::vector<UnmapCallback> unmap_callbacks_;
    std::vector<DestroyCallback> destroy_callbacks_;

    Listener map_listener_;
    Listener unmap_listener_;
    Listener destroy_listener_;
    Listener configure_listener_;
    Listener acknowledge_configure_listener_;

    static void on_map(wl_listener* listener, void* data);
    static void on_unmap(wl_listener* listener, void* data);
    static void on_destroy(wl_listener* listener, void* data);
    static void on_configure(wl_listener* listener, void* data);
    static void on_acknowledge_configure(wl_listener* listener, void* data);
};

class LayerShell {
public:
    LayerShell(Compositor* compositor);
    ~LayerShell();

    LayerShell(const LayerShell&) = delete;
    LayerShell& operator=(const LayerShell&) = delete;

    // Getters
    wlr_layer_shell_v1* wlr_layer_shell() const { return layer_shell_.get(); }

    // Layer surface management
    LayerSurface* create_layer_surface(wlr_layer_surface_v1* layer_surface);
    void destroy_layer_surface(LayerSurface* surface);
    LayerSurface* layer_surface_for_output(Output* output, LayerShellLayer layer) const;

    // Events
    using LayerSurfaceCallback = std::function<void(LayerSurface*)>;
    void on_new_layer_surface(LayerSurfaceCallback cb) { new_layer_surface_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    UniqueWlrLayerShell layer_shell_;

    std::vector<std::unique_ptr<LayerSurface>> layer_surfaces_;
    std::vector<LayerSurfaceCallback> new_layer_surface_callbacks_;

    Listener new_layer_surface_listener_;

    static void on_new_layer_surface(wl_listener* listener, void* data);
};

}  // namespace silenwm