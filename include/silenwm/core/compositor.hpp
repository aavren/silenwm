#pragma once

#include "silenwm/common/config.hpp"

#include <memory>
#include <string>

struct wl_display;
namespace Json { class Value; }

namespace silenwm {

struct CompositorImpl;

class Compositor {
public:
    explicit Compositor(ConfigManager& config_manager);
    ~Compositor();

    Compositor(const Compositor&) = delete;
    Compositor& operator=(const Compositor&) = delete;
    Compositor(Compositor&&) = delete;
    Compositor& operator=(Compositor&&) = delete;

    int run();
    void terminate();

    wl_display* display() const;
    const Config& config() const;
    ConfigManager& config_manager();

    bool reload_config();
    bool set_settings(const Json::Value& changes, std::string& error);
    bool record_shortcut(bool active);
    bool try_display(const Json::Value& request, std::string& error);
    bool finish_display(bool keep, std::string& error);
    std::string state_json() const;

    bool focus_view(int id);
    bool close_view(int id);
    bool toggle_floating(int id);
    bool toggle_fullscreen(int id);
    bool focus_workspace(int index, const std::string& output_name);
    bool move_view_to_workspace(int id, int index);
    bool open_launcher();
    bool open_terminal();
    bool open_switcher();
    bool identify_outputs();
    bool screenshot(const std::string& mode, std::string& error);
    bool launch(const std::string& command);
    void quit();

private:
    std::unique_ptr<CompositorImpl> impl_;
};

}  // namespace silenwm
