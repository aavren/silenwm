#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include "silenwm/common/math.hpp"
#include <string>
#include <vector>
#include <functional>

struct wlr_output;
struct wlr_output_mode;
struct wlr_output_layout_output;
struct wlr_scene_output;

namespace silenwm {

class Compositor;
class Scene;

class Output {
public:
    Output(Compositor* compositor, wlr_output* wlr_output);
    ~Output();

    Output(const Output&) = delete;
    Output& operator=(const Output&) = delete;
    Output(Output&&) = delete;
    Output& operator=(Output&&) = delete;

    // Configuration
    bool configure(const Config::MonitorConfig::MonitorRule& rule = {});
    void apply_mode(wlr_output_mode* mode);
    void set_transform(int transform);
    void set_scale(float scale);
    void set_position(int x, int y);
    void set_enabled(bool enabled);

    // Getters
    wlr_output* wlr_output() const { return wlr_output_; }
    const std::string& name() const { return name_; }
    const Rect& geometry() const { return geometry_; }
    const Size& physical_size() const { return physical_size_; }
    float scale() const { return scale_; }
    int transform() const { return transform_; }
    bool enabled() const { return enabled_; }
    bool primary() const { return primary_; }
    wlr_scene_output* scene_output() const { return scene_output_; }

    // State
    void set_geometry(const Rect& geom) { geometry_ = geom; }
    void set_physical_size(const Size& size) { physical_size_ = size; }
    void set_scale(float s) { scale_ = s; }
    void set_transform(int t) { transform_ = t; }
    void set_enabled(bool e) { enabled_ = e; }
    void set_primary(bool p) { primary_ = p; }

    // Modes
    const std::vector<wlr_output_mode*>& modes() const { return modes_; }
    wlr_output_mode* current_mode() const { return current_mode_; }
    wlr_output_mode* preferred_mode() const { return preferred_mode_; }

    // Frame callback
    using FrameCallback = std::function<void()>;
    void on_frame(FrameCallback cb) { frame_callback_ = std::move(cb); }
    void trigger_frame() { if (frame_callback_) frame_callback_(); }

private:
    Compositor* compositor_;
    wlr_output* wlr_output_ = nullptr;
    wlr_scene_output* scene_output_ = nullptr;

    std::string name_;
    std::string make_;
    std::string model_;
    std::string serial_;

    Rect geometry_;
    Size physical_size_;
    float scale_ = 1.0f;
    int transform_ = 0;  // WL_OUTPUT_TRANSFORM_NORMAL
    bool enabled_ = false;
    bool primary_ = false;

    std::vector<wlr_output_mode*> modes_;
    wlr_output_mode* current_mode_ = nullptr;
    wlr_output_mode* preferred_mode_ = nullptr;

    FrameCallback frame_callback_;

    // Listeners
    Listener frame_listener_;
    Listener destroy_listener_;
    Listener request_mode_listener_;
    Listener request_transform_listener_;
    Listener request_scale_listener_;

    // Static callbacks
    static void on_frame(wl_listener* listener, void* data);
    static void on_destroy(wl_listener* listener, void* data);
    static void on_request_mode(wl_listener* listener, void* data);
    static void on_request_transform(wl_listener* listener, void* data);
    static void on_request_scale(wl_listener* listener, void* data);
};

class OutputManager {
public:
    OutputManager(Compositor* compositor);
    ~OutputManager();

    OutputManager(const OutputManager&) = delete;
    OutputManager& operator=(const OutputManager&) = delete;

    // Output handling
    Output* create_output(wlr_output* wlr_output);
    void destroy_output(Output* output);
    Output* output_at(const Point& point) const;
    Output* output_by_name(const std::string& name) const;
    Output* primary_output() const;

    const std::vector<std::unique_ptr<Output>>& outputs() const { return outputs_; }

    // Layout
    void arrange_outputs();
    void apply_monitor_rules(const Config::MonitorConfig& config);

    // Events
    using OutputCallback = std::function<void(Output*)>;
    void on_output_added(OutputCallback cb) { output_added_callbacks_.push_back(std::move(cb)); }
    void on_output_removed(OutputCallback cb) { output_removed_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    std::vector<std::unique_ptr<Output>> outputs_;
    std::vector<OutputCallback> output_added_callbacks_;
    std::vector<OutputCallback> output_removed_callbacks_;

    // Listener for new outputs
    Listener new_output_listener_;

    static void on_new_output(wl_listener* listener, void* data);
};

}  // namespace silenwm