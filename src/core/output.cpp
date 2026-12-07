#include "silenwm/core/output.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/core/scene.hpp"
#include "silenwm/common/logging.hpp"
#include <wayland-server-core.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>

namespace silenwm {

Output::Output(Compositor* compositor, wlr_output* wlr_output)
    : compositor_(compositor)
    , wlr_output_(wlr_output) {
    name_ = wlr_output->name;

    // Set up listeners
    frame_listener_.init([this](wl_listener* listener, void* data) { on_frame(listener, data); });
    frame_listener_.add(&wlr_output_->events.frame);

    destroy_listener_.init([this](wl_listener* listener, void* data) { on_destroy(listener, data); });
    destroy_listener_.add(&wlr_output_->events.destroy);

    request_mode_listener_.init([this](wl_listener* listener, void* data) { on_request_mode(listener, data); });
    request_mode_listener_.add(&wlr_output_->events.request_mode);

    request_transform_listener_.init([this](wl_listener* listener, void* data) { on_request_transform(listener, data); });
    request_transform_listener_.add(&wlr_output_->events.request_transform);

    request_scale_listener_.init([this](wl_listener* listener, void* data) { on_request_scale(listener, data); });
    request_scale_listener_.add(&wlr_output_->events.request_scale);

    // Get output info
    make_ = wlr_output->make ? wlr_output->make : "";
    model_ = wlr_output->model ? wlr_output->model : "";
    serial_ = wlr_output->serial ? wlr_output->serial : "";

    // Get modes
    for (size_t i = 0; i < wlr_output->modes_len; ++i) {
        modes_.push_back(&wlr_output->modes[i]);
    }
    current_mode_ = wlr_output->current_mode;
    preferred_mode_ = wlr_output_preferred_mode(wlr_output);

    // Create scene output
    scene_output_ = compositor_->scene_manager().create_scene_output(this);

    LOG_INFO("Created output: {}", name_);
}

Output::~Output() {
    if (scene_output_) {
        compositor_->scene_manager().destroy_scene_output(scene_output_);
    }
    LOG_INFO("Destroyed output: {}", name_);
}

bool Output::configure(const Config::MonitorConfig::MonitorRule& rule) {
    if (rule.enabled) {
        set_enabled(true);
    }

    if (rule.mode) {
        // Find matching mode
        for (auto* mode : modes_) {
            if (mode->width == rule.mode->width &&
                mode->height == rule.mode->height &&
                mode->refresh == rule.mode->refresh) {
                apply_mode(mode);
                break;
            }
        }
    }

    if (rule.position) {
        set_position(rule.position->x, rule.position->y);
    }

    if (rule.scale) {
        set_scale(*rule.scale);
    }

    if (rule.transform) {
        set_transform(*rule.transform);
    }

    if (rule.primary) {
        set_primary(true);
    }

    return true;
}

void Output::apply_mode(wlr_output_mode* mode) {
    if (!mode) return;

    struct wlr_output_state state;
    wlr_output_state_init(&state);
    wlr_output_state_set_mode(&state, mode);
    wlr_output_state_set_enabled(&state, true);

    int ret = wlr_output_commit_state(wlr_output_, &state);
    wlr_output_state_finish(&state);

    if (ret != 0) {
        LOG_ERROR("Failed to apply mode to output {}", name_);
    } else {
        current_mode_ = mode;
        LOG_INFO("Applied mode {}x{}@{} to output {}", mode->width, mode->height, mode->refresh, name_);
    }
}

void Output::set_transform(int transform) {
    struct wlr_output_state state;
    wlr_output_state_init(&state);
    wlr_output_state_set_transform(&state, static_cast<wl_output_transform>(transform));
    int ret = wlr_output_commit_state(wlr_output_, &state);
    wlr_output_state_finish(&state);

    if (ret == 0) {
        transform_ = transform;
    }
}

void Output::set_scale(float scale) {
    struct wlr_output_state state;
    wlr_output_state_init(&state);
    wlr_output_state_set_scale(&state, scale);
    int ret = wlr_output_commit_state(wlr_output_, &state);
    wlr_output_state_finish(&state);

    if (ret == 0) {
        scale_ = scale;
    }
}

void Output::set_position(int x, int y) {
    wlr_output_layout_add(compositor_->output_layout(), wlr_output_, x, y);
    geometry_.x = x;
    geometry_.y = y;
}

void Output::set_enabled(bool enabled) {
    struct wlr_output_state state;
    wlr_output_state_init(&state);
    wlr_output_state_set_enabled(&state, enabled);
    int ret = wlr_output_commit_state(wlr_output_, &state);
    wlr_output_state_finish(&state);

    if (ret == 0) {
        enabled_ = enabled;
    }
}

void Output::on_frame(wl_listener* listener, void* data) {
    auto* self = static_cast<Output*>(listener->data);
    self->trigger_frame();
    self->compositor_->schedule_render();
}

void Output::on_destroy(wl_listener* listener, void* data) {
    auto* self = static_cast<Output*>(listener->data);
    self->compositor_->remove_output(self);
    // The OutputManager will handle destruction
}

void Output::on_request_mode(wl_listener* listener, void* data) {
    auto* self = static_cast<Output*>(listener->data);
    auto* event = static_cast<wlr_output_event_request_mode*>(data);
    self->apply_mode(event->mode);
}

void Output::on_request_transform(wl_listener* listener, void* data) {
    auto* self = static_cast<Output*>(listener->data);
    auto* event = static_cast<wlr_output_event_request_transform*>(data);
    self->set_transform(event->transform);
}

void Output::on_request_scale(wl_listener* listener, void* data) {
    auto* self = static_cast<Output*>(listener->data);
    auto* event = static_cast<wlr_output_event_request_scale*>(data);
    self->set_scale(event->scale);
}

OutputManager::OutputManager(Compositor* compositor)
    : compositor_(compositor) {
    new_output_listener_.init([this](wl_listener* listener, void* data) { on_new_output(listener, data); });
    new_output_listener_.add(&compositor_->backend()->events.new_output);
}

OutputManager::~OutputManager() = default;

Output* OutputManager::create_output(wlr_output* wlr_output) {
    auto output = std::make_unique<Output>(compositor_, wlr_output);
    Output* ptr = output.get();
    outputs_.push_back(std::move(output));
    compositor_->add_output(ptr);

    // Apply monitor rules from config
    apply_monitor_rules(compositor_->config().monitor_config);

    // Notify callbacks
    for (auto& cb : output_added_callbacks_) {
        cb(ptr);
    }

    // Arrange outputs
    arrange_outputs();

    // Create workspace for this output if per-monitor workspaces enabled
    if (compositor_->config().workspace.per_monitor) {
        compositor_->create_workspace(0, ptr);
    }

    return ptr;
}

void OutputManager::destroy_output(Output* output) {
    auto it = std::find_if(outputs_.begin(), outputs_.end(),
        [output](const std::unique_ptr<Output>& o) { return o.get() == output; });
    if (it != outputs_.end()) {
        compositor_->remove_output(output);

        for (auto& cb : output_removed_callbacks_) {
            cb(output);
        }

        outputs_.erase(it);
    }
}

Output* OutputManager::output_at(const Point& point) const {
    return compositor_->output_at(point);
}

Output* OutputManager::output_by_name(const std::string& name) const {
    for (auto& output : outputs_) {
        if (output->name() == name) {
            return output.get();
        }
    }
    return nullptr;
}

Output* OutputManager::primary_output() const {
    for (auto& output : outputs_) {
        if (output->primary()) {
            return output.get();
        }
    }
    return outputs_.empty() ? nullptr : outputs_.front().get();
}

void OutputManager::arrange_outputs() {
    // Auto-arrange outputs based on configuration
    // For now, just place them side by side
    int x = 0;
    for (auto& output : outputs_) {
        if (output->enabled()) {
            output->set_position(x, 0);
            x += output->geometry().width;
        }
    }
}

void OutputManager::apply_monitor_rules(const Config::MonitorConfig& config) {
    for (auto& output : outputs_) {
        for (const auto& rule : config.rules) {
            if (rule.matches(output->name(), output->make(), output->model(), output->serial())) {
                output->configure(rule);
                break;
            }
        }
    }
}

void OutputManager::on_new_output(wl_listener* listener, void* data) {
    auto* self = static_cast<OutputManager*>(listener->data);
    auto* wlr_output = static_cast<wlr_output*>(data);
    self->create_output(wlr_output);
}

}  // namespace silenwm