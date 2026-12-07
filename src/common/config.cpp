#include "silenwm/common/config.hpp"
#include "silenwm/common/logging.hpp"
#include <toml++/toml.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

namespace silenwm {

namespace {

template <typename T>
T read_value(const toml::node_view<const toml::node>& view, T fallback) {
    if (auto value = view.value<T>()) {
        return *value;
    }
    return fallback;
}

Color read_color(const toml::node_view<const toml::node>& view, const Color& fallback) {
    if (const toml::node* node = view.node()) {
        if (auto str = node->as_string()) {
            if (auto color = Color::try_from_hex(str->get())) {
                return *color;
            }
        }
    }
    return fallback;
}

}  // namespace

Color Color::from_hex(const std::string& hex) {
    auto result = try_from_hex(hex);
    if (!result) {
        LOG_WARN("Invalid color hex '{}', using black", hex);
        return Color{0.0f, 0.0f, 0.0f, 1.0f};
    }
    return *result;
}

std::optional<Color> Color::try_from_hex(const std::string& hex) {
    std::string clean = hex;
    if (!clean.empty() && clean[0] == '#') {
        clean = clean.substr(1);
    }
    if (clean.length() == 3) {
        std::string expanded;
        expanded.reserve(6);
        for (char c : clean) {
            expanded.push_back(c);
            expanded.push_back(c);
        }
        clean = expanded;
    }
    if (clean.length() != 6) {
        return std::nullopt;
    }
    try {
        int r = std::stoi(clean.substr(0, 2), nullptr, 16);
        int g = std::stoi(clean.substr(2, 2), nullptr, 16);
        int b = std::stoi(clean.substr(4, 2), nullptr, 16);
        return Color{static_cast<float>(r) / 255.0f,
                     static_cast<float>(g) / 255.0f,
                     static_cast<float>(b) / 255.0f, 1.0f};
    } catch (...) {
        return std::nullopt;
    }
}

std::string Color::to_hex() const {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "#%02X%02X%02X",
                  static_cast<int>(std::clamp(r, 0.0f, 1.0f) * 255.0f),
                  static_cast<int>(std::clamp(g, 0.0f, 1.0f) * 255.0f),
                  static_cast<int>(std::clamp(b, 0.0f, 1.0f) * 255.0f));
    return std::string(buf);
}

ConfigManager::ConfigManager() {
    apply_defaults(config_);
}

ConfigManager::~ConfigManager() = default;

std::vector<std::filesystem::path> ConfigManager::default_config_paths() {
    std::vector<std::filesystem::path> paths;
    if (const char* env = std::getenv("SILENWM_CONFIG")) {
        paths.emplace_back(env);
    }
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME")) {
        paths.emplace_back(std::filesystem::path(xdg) / "silenwm" / "config.toml");
    }
    if (const char* home = std::getenv("HOME")) {
        paths.emplace_back(std::filesystem::path(home) / ".config" / "silenwm" / "config.toml");
    }
    paths.emplace_back("/etc/silenwm/config.toml");
    return paths;
}

bool ConfigManager::load() {
    for (const auto& path : default_config_paths()) {
        if (std::filesystem::exists(path)) {
            return load_from(path);
        }
    }
    LOG_INFO("No configuration file found, using defaults");
    apply_defaults(config_);
    config_.valid = true;
    config_.config_path = user_config_path();
    save(config_.config_path);
    return true;
}

std::filesystem::path ConfigManager::user_config_path() {
    if (const char* env = std::getenv("SILENWM_CONFIG")) {
        return env;
    }
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME")) {
        return std::filesystem::path(xdg) / "silenwm" / "config.toml";
    }
    if (const char* home = std::getenv("HOME")) {
        return std::filesystem::path(home) / ".config" / "silenwm" / "config.toml";
    }
    return "/etc/silenwm/config.toml";
}

bool ConfigManager::load_from(const std::filesystem::path& path) {
    LOG_INFO("Loading configuration from {}", path.string());
    try {
        std::ifstream file(path);
        if (!file) {
            LOG_ERROR("Failed to open config file {}", path.string());
            return false;
        }
        std::string content((std::istreambuf_iterator<char>(file)),
                            std::istreambuf_iterator<char>());
        auto tbl = toml::parse(content);

        Config new_config;
        apply_defaults(new_config);
        if (!parse_toml(tbl, new_config)) {
            return false;
        }
        validate(new_config);
        for (const auto& warn : new_config.warnings) {
            LOG_WARN("Config: {}", warn);
        }
        if (!new_config.errors.empty()) {
            for (const auto& err : new_config.errors) {
                LOG_ERROR("Config: {}", err);
            }
            return false;
        }
        new_config.config_path = path;
        new_config.valid = true;
        config_ = std::move(new_config);
        last_loaded_path_ = path;
        for (const auto& cb : change_callbacks_) {
            cb(config_);
        }
        LOG_INFO("Configuration loaded");
        return true;
    } catch (const toml::parse_error& e) {
        LOG_ERROR("TOML parse error: {}", e.what());
        return false;
    } catch (const std::exception& e) {
        LOG_ERROR("Failed to load config: {}", e.what());
        return false;
    }
}

bool ConfigManager::save(const std::filesystem::path& path) {
    std::filesystem::path target = path.empty() ? config_.config_path : path;
    if (target.empty()) {
        target = user_config_path();
    }
    try {
        if (auto parent = target.parent_path(); !parent.empty()) {
            std::filesystem::create_directories(parent);
        }

        toml::table tbl;
        tbl.insert("general", toml::table{{"name", config_.general.name}});

        toml::table layout_tbl;
        layout_tbl.insert("mode", config_.layout.mode);
        layout_tbl.insert("master_ratio", config_.layout.master_ratio);
        layout_tbl.insert("outer_gap", config_.layout.outer_gap);
        layout_tbl.insert("inner_gap", config_.layout.inner_gap);
        tbl.insert("layout", std::move(layout_tbl));

        toml::table app_tbl;
        app_tbl.insert("border_width", config_.appearance.border_width);
        app_tbl.insert("focused_border", config_.appearance.focused_border.to_hex());
        app_tbl.insert("unfocused_border", config_.appearance.unfocused_border.to_hex());
        app_tbl.insert("background", config_.appearance.background.to_hex());
        app_tbl.insert("surface", config_.appearance.surface.to_hex());
        app_tbl.insert("accent", config_.appearance.accent.to_hex());
        app_tbl.insert("primary_text", config_.appearance.primary_text.to_hex());
        app_tbl.insert("secondary_text", config_.appearance.secondary_text.to_hex());
        app_tbl.insert("wallpaper", config_.appearance.wallpaper);
        app_tbl.insert("wallpaper_mode", config_.appearance.wallpaper_mode);
        tbl.insert("appearance", std::move(app_tbl));

        toml::table kb_tbl;
        const auto& kb = config_.keybindings;
        kb_tbl.insert("terminal", kb.terminal);
        kb_tbl.insert("launcher", kb.launcher);
        kb_tbl.insert("close_window", kb.close_window);
        kb_tbl.insert("toggle_floating", kb.toggle_floating);
        kb_tbl.insert("toggle_fullscreen", kb.toggle_fullscreen);
        kb_tbl.insert("focus_left", kb.focus_left);
        kb_tbl.insert("focus_down", kb.focus_down);
        kb_tbl.insert("focus_up", kb.focus_up);
        kb_tbl.insert("focus_right", kb.focus_right);
        kb_tbl.insert("move_left", kb.move_left);
        kb_tbl.insert("move_down", kb.move_down);
        kb_tbl.insert("move_up", kb.move_up);
        kb_tbl.insert("move_right", kb.move_right);
        for (int i = 1; i <= 9; ++i) {
            const std::string key = "workspace_" + std::to_string(i);
            const std::string move_key = "move_to_workspace_" + std::to_string(i);
            const std::string* value = nullptr;
            const std::string* move_value = nullptr;
            switch (i) {
                case 1: value = &kb.workspace_1; move_value = &kb.move_to_workspace_1; break;
                case 2: value = &kb.workspace_2; move_value = &kb.move_to_workspace_2; break;
                case 3: value = &kb.workspace_3; move_value = &kb.move_to_workspace_3; break;
                case 4: value = &kb.workspace_4; move_value = &kb.move_to_workspace_4; break;
                case 5: value = &kb.workspace_5; move_value = &kb.move_to_workspace_5; break;
                case 6: value = &kb.workspace_6; move_value = &kb.move_to_workspace_6; break;
                case 7: value = &kb.workspace_7; move_value = &kb.move_to_workspace_7; break;
                case 8: value = &kb.workspace_8; move_value = &kb.move_to_workspace_8; break;
                case 9: value = &kb.workspace_9; move_value = &kb.move_to_workspace_9; break;
                default: break;
            }
            if (value) {
                kb_tbl.insert(key, *value);
                kb_tbl.insert(move_key, *move_value);
            }
        }
        kb_tbl.insert("open_settings", kb.open_settings);
        kb_tbl.insert("reload_config", kb.reload_config);
        kb_tbl.insert("terminal_command", kb.terminal_command);
        kb_tbl.insert("launcher_command", kb.launcher_command);
        kb_tbl.insert("settings_command", kb.settings_command);
        kb_tbl.insert("lock_command", kb.lock_command);
        kb_tbl.insert("quit", kb.quit);
        tbl.insert("keybindings", std::move(kb_tbl));

        toml::table input_tbl;
        toml::table kb_cfg;
        kb_cfg.insert("layout", config_.input.keyboard.layout);
        kb_cfg.insert("variant", config_.input.keyboard.variant);
        kb_cfg.insert("options", config_.input.keyboard.options);
        kb_cfg.insert("repeat_rate", config_.input.keyboard.repeat_rate);
        kb_cfg.insert("repeat_delay", config_.input.keyboard.repeat_delay);
        input_tbl.insert("keyboard", std::move(kb_cfg));
        toml::table mouse_cfg;
        mouse_cfg.insert("sensitivity", config_.input.mouse.sensitivity);
        mouse_cfg.insert("acceleration", config_.input.mouse.acceleration);
        mouse_cfg.insert("natural_scrolling", config_.input.mouse.natural_scrolling);
        mouse_cfg.insert("tap_to_click", config_.input.mouse.tap_to_click);
        input_tbl.insert("mouse", std::move(mouse_cfg));
        tbl.insert("input", std::move(input_tbl));

        toml::table monitors_tbl;
        toml::array rules_arr;
        for (const auto& rule : config_.monitors.rules) {
            toml::table r;
            r.insert("name", rule.name);
            r.insert("x", rule.x);
            r.insert("y", rule.y);
            r.insert("width", rule.width);
            r.insert("height", rule.height);
            r.insert("refresh_rate", rule.refresh_rate);
            r.insert("scale", rule.scale);
            r.insert("transform", rule.transform);
            r.insert("enabled", rule.enabled);
            r.insert("primary", rule.primary);
            rules_arr.push_back(std::move(r));
        }
        monitors_tbl.insert("rules", std::move(rules_arr));
        tbl.insert("monitors", std::move(monitors_tbl));

        toml::table ws_tbl;
        ws_tbl.insert("count", config_.workspaces.count);
        ws_tbl.insert("per_monitor", config_.workspaces.per_monitor);
        ws_tbl.insert("persistent", config_.workspaces.persistent);
        tbl.insert("workspaces", std::move(ws_tbl));

        toml::table wm_tbl;
        wm_tbl.insert("focus_follows_mouse", config_.window_management.focus_follows_mouse);
        wm_tbl.insert("click_to_focus", config_.window_management.click_to_focus);
        wm_tbl.insert("center_floating", config_.window_management.center_floating);
        wm_tbl.insert("border_width", config_.window_management.border_width);
        wm_tbl.insert("animate", config_.window_management.animate);
        wm_tbl.insert("animation_duration", config_.window_management.animation_duration);
        tbl.insert("window_management", std::move(wm_tbl));

        toml::table panel_tbl;
        panel_tbl.insert("position", config_.panel.position == PanelConfig::Position::Top ? "top" :
                         config_.panel.position == PanelConfig::Position::Bottom ? "bottom" :
                         config_.panel.position == PanelConfig::Position::Left ? "left" : "right");
        panel_tbl.insert("height", config_.panel.height);
        panel_tbl.insert("width", config_.panel.width);
        panel_tbl.insert("visible", config_.panel.visible);
        panel_tbl.insert("auto_hide", config_.panel.auto_hide);
        toml::array modules;
        for (const auto& mod : config_.panel.modules) {
            modules.push_back(mod);
        }
        panel_tbl.insert("modules", std::move(modules));
        tbl.insert("panel", std::move(panel_tbl));

        toml::table startup_tbl;
        toml::array apps;
        for (const auto& app : config_.startup.applications) {
            apps.push_back(app);
        }
        startup_tbl.insert("applications", std::move(apps));
        tbl.insert("startup", std::move(startup_tbl));

        toml::table anim_tbl;
        anim_tbl.insert("enabled", config_.animations.enabled);
        anim_tbl.insert("duration", config_.animations.duration);
        anim_tbl.insert("easing", config_.animations.easing);
        tbl.insert("animations", std::move(anim_tbl));

        std::ofstream out(target);
        if (!out) {
            LOG_ERROR("Failed to write config to {}", target.string());
            return false;
        }
        out << tbl;
        config_.config_path = target;
        LOG_INFO("Configuration saved to {}", target.string());
        return true;
    } catch (const std::exception& e) {
        LOG_ERROR("Failed to save config: {}", e.what());
        return false;
    }
}

bool ConfigManager::reload() {
    if (last_loaded_path_.empty()) {
        return load();
    }
    return load_from(last_loaded_path_);
}

void ConfigManager::validate(Config& cfg) {
    cfg.errors.clear();
    cfg.warnings.clear();

    if (!std::isfinite(cfg.layout.master_ratio) ||
        cfg.layout.master_ratio < 0.1f || cfg.layout.master_ratio > 0.9f) {
        cfg.warnings.push_back("master_ratio outside 0.1..0.9, clamping to 0.60");
        cfg.layout.master_ratio = 0.60f;
    }
    cfg.layout.outer_gap = std::min(cfg.layout.outer_gap, 256u);
    cfg.layout.inner_gap = std::min(cfg.layout.inner_gap, 256u);
    cfg.appearance.border_width = std::min(cfg.appearance.border_width, 32u);

    static const std::vector<std::string> valid_modes = {
        "tiling", "vertical", "grid", "monocle", "floating"};
    if (std::find(valid_modes.begin(), valid_modes.end(), cfg.layout.mode) == valid_modes.end()) {
        cfg.warnings.push_back("Unknown layout mode '" + cfg.layout.mode + "', using tiling");
        cfg.layout.mode = "tiling";
    }

    if (cfg.workspaces.count < 1 || cfg.workspaces.count > 32) {
        cfg.warnings.push_back("workspace count outside 1..32, clamping");
        cfg.workspaces.count = std::clamp(cfg.workspaces.count, 1, 32);
    }
    if (cfg.panel.height < 16 || cfg.panel.height > 200) {
        cfg.warnings.push_back("panel height outside 16..200, clamping");
        cfg.panel.height = std::clamp(cfg.panel.height, 16, 200);
    }
    cfg.window_management.animation_duration =
        std::clamp(cfg.window_management.animation_duration, 0, 2000);
    cfg.animations.duration = std::clamp(cfg.animations.duration, 0, 2000);
}

bool ConfigManager::parse_toml(const toml::table& tbl, Config& cfg) {
    try {
        cfg.general.name = read_value<std::string>(tbl["general"]["name"], "SilenWM");
        cfg.layout.mode = read_value<std::string>(tbl["layout"]["mode"], "tiling");
        cfg.layout.master_ratio =
            read_value<double>(tbl["layout"]["master_ratio"], 0.60);
        cfg.layout.master_ratio = static_cast<float>(cfg.layout.master_ratio);
        cfg.layout.outer_gap = static_cast<uint32_t>(std::clamp<int64_t>(
            read_value<int64_t>(tbl["layout"]["outer_gap"], 8), 0, 256));
        cfg.layout.inner_gap = static_cast<uint32_t>(std::clamp<int64_t>(
            read_value<int64_t>(tbl["layout"]["inner_gap"], 6), 0, 256));

        const auto appearance = tbl["appearance"];
        cfg.appearance.border_width = static_cast<uint32_t>(std::clamp<int64_t>(
            read_value<int64_t>(appearance["border_width"], 2), 0, 32));
        cfg.appearance.focused_border = read_color(
            appearance["focused_border"], AppearanceConfig().focused_border);
        cfg.appearance.unfocused_border = read_color(
            appearance["unfocused_border"], AppearanceConfig().unfocused_border);
        cfg.appearance.background = read_color(
            appearance["background"], AppearanceConfig().background);
        cfg.appearance.surface = read_color(
            appearance["surface"], AppearanceConfig().surface);
        cfg.appearance.accent = read_color(
            appearance["accent"], AppearanceConfig().accent);
        cfg.appearance.primary_text = read_color(
            appearance["primary_text"], AppearanceConfig().primary_text);
        cfg.appearance.secondary_text = read_color(
            appearance["secondary_text"], AppearanceConfig().secondary_text);
        cfg.appearance.wallpaper =
            read_value<std::string>(appearance["wallpaper"], "");
        cfg.appearance.wallpaper_mode =
            read_value<std::string>(appearance["wallpaper_mode"], "fill");

        const auto kb = tbl["keybindings"];
        cfg.keybindings.terminal = read_value<std::string>(kb["terminal"], "Super+Return");
        cfg.keybindings.launcher = read_value<std::string>(kb["launcher"], "Super+Space");
        cfg.keybindings.close_window = read_value<std::string>(kb["close_window"], "Super+Q");
        cfg.keybindings.toggle_floating =
            read_value<std::string>(kb["toggle_floating"], cfg.keybindings.toggle_floating);
        cfg.keybindings.toggle_fullscreen =
            read_value<std::string>(kb["toggle_fullscreen"], cfg.keybindings.toggle_fullscreen);
        cfg.keybindings.focus_left = read_value<std::string>(kb["focus_left"], "Super+H");
        cfg.keybindings.focus_down = read_value<std::string>(kb["focus_down"], "Super+J");
        cfg.keybindings.focus_up = read_value<std::string>(kb["focus_up"], "Super+K");
        cfg.keybindings.focus_right = read_value<std::string>(kb["focus_right"], "Super+L");
        cfg.keybindings.move_left = read_value<std::string>(kb["move_left"], "Super+Shift+H");
        cfg.keybindings.move_down = read_value<std::string>(kb["move_down"], "Super+Shift+J");
        cfg.keybindings.move_up = read_value<std::string>(kb["move_up"], "Super+Shift+K");
        cfg.keybindings.move_right = read_value<std::string>(kb["move_right"], "Super+Shift+L");
        cfg.keybindings.workspace_1 = read_value<std::string>(kb["workspace_1"], "Super+1");
        cfg.keybindings.workspace_2 = read_value<std::string>(kb["workspace_2"], "Super+2");
        cfg.keybindings.workspace_3 = read_value<std::string>(kb["workspace_3"], "Super+3");
        cfg.keybindings.workspace_4 = read_value<std::string>(kb["workspace_4"], "Super+4");
        cfg.keybindings.workspace_5 = read_value<std::string>(kb["workspace_5"], "Super+5");
        cfg.keybindings.workspace_6 = read_value<std::string>(kb["workspace_6"], "Super+6");
        cfg.keybindings.workspace_7 = read_value<std::string>(kb["workspace_7"], "Super+7");
        cfg.keybindings.workspace_8 = read_value<std::string>(kb["workspace_8"], "Super+8");
        cfg.keybindings.workspace_9 = read_value<std::string>(kb["workspace_9"], "Super+9");
        cfg.keybindings.move_to_workspace_1 =
            read_value<std::string>(kb["move_to_workspace_1"], "Super+Shift+1");
        cfg.keybindings.move_to_workspace_2 =
            read_value<std::string>(kb["move_to_workspace_2"], "Super+Shift+2");
        cfg.keybindings.move_to_workspace_3 =
            read_value<std::string>(kb["move_to_workspace_3"], "Super+Shift+3");
        cfg.keybindings.move_to_workspace_4 =
            read_value<std::string>(kb["move_to_workspace_4"], "Super+Shift+4");
        cfg.keybindings.move_to_workspace_5 =
            read_value<std::string>(kb["move_to_workspace_5"], "Super+Shift+5");
        cfg.keybindings.move_to_workspace_6 =
            read_value<std::string>(kb["move_to_workspace_6"], "Super+Shift+6");
        cfg.keybindings.move_to_workspace_7 =
            read_value<std::string>(kb["move_to_workspace_7"], "Super+Shift+7");
        cfg.keybindings.move_to_workspace_8 =
            read_value<std::string>(kb["move_to_workspace_8"], "Super+Shift+8");
        cfg.keybindings.move_to_workspace_9 =
            read_value<std::string>(kb["move_to_workspace_9"], "Super+Shift+9");
        cfg.keybindings.open_settings =
            read_value<std::string>(kb["open_settings"], "Super+I");
        cfg.keybindings.reload_config =
            read_value<std::string>(kb["reload_config"], "Super+Shift+R");
        cfg.keybindings.terminal_command =
            read_value<std::string>(kb["terminal_command"], "foot");
        cfg.keybindings.launcher_command =
            read_value<std::string>(kb["launcher_command"], "silen-launcher");
        cfg.keybindings.settings_command =
            read_value<std::string>(kb["settings_command"], "silen-settings");
        cfg.keybindings.lock_command =
            read_value<std::string>(kb["lock_command"], "silen-lock");
        cfg.keybindings.quit = read_value<std::string>(kb["quit"], "Super+Shift+E");

        const auto input = tbl["input"];
        cfg.input.keyboard.layout =
            read_value<std::string>(input["keyboard"]["layout"], "us");
        cfg.input.keyboard.variant =
            read_value<std::string>(input["keyboard"]["variant"], "");
        cfg.input.keyboard.options =
            read_value<std::string>(input["keyboard"]["options"], "");
        cfg.input.keyboard.repeat_rate = static_cast<int>(
            read_value<int64_t>(input["keyboard"]["repeat_rate"], 25));
        cfg.input.keyboard.repeat_delay = static_cast<int>(
            read_value<int64_t>(input["keyboard"]["repeat_delay"], 200));
        cfg.input.mouse.sensitivity =
            read_value<double>(input["mouse"]["sensitivity"], 1.0);
        cfg.input.mouse.acceleration =
            read_value<double>(input["mouse"]["acceleration"], 1.0);
        cfg.input.mouse.natural_scrolling =
            read_value<bool>(input["mouse"]["natural_scrolling"], false);
        cfg.input.mouse.tap_to_click =
            read_value<bool>(input["mouse"]["tap_to_click"], true);

        if (auto rules = tbl["monitors"]["rules"].as_array()) {
            for (const auto& node : *rules) {
                if (!node.is_table()) {
                    continue;
                }
                auto& rule = cfg.monitors.rules.emplace_back();
                const auto& rt = *node.as_table();
                rule.name = read_value<std::string>(rt["name"], "");
                rule.x = static_cast<int>(read_value<int64_t>(rt["x"], 0));
                rule.y = static_cast<int>(read_value<int64_t>(rt["y"], 0));
                rule.width = static_cast<int>(read_value<int64_t>(rt["width"], 0));
                rule.height = static_cast<int>(read_value<int64_t>(rt["height"], 0));
                rule.refresh_rate =
                    static_cast<int>(read_value<int64_t>(rt["refresh_rate"], 0));
                rule.scale = static_cast<float>(read_value<double>(rt["scale"], 1.0));
                rule.transform = static_cast<int>(read_value<int64_t>(rt["transform"], 0));
                rule.enabled = read_value<bool>(rt["enabled"], true);
                rule.primary = read_value<bool>(rt["primary"], false);
            }
        }

        cfg.workspaces.count = static_cast<int>(
            read_value<int64_t>(tbl["workspaces"]["count"], 9));
        cfg.workspaces.per_monitor =
            read_value<bool>(tbl["workspaces"]["per_monitor"], true);
        cfg.workspaces.persistent =
            read_value<bool>(tbl["workspaces"]["persistent"], false);

        const auto wm = tbl["window_management"];
        cfg.window_management.focus_follows_mouse =
            read_value<bool>(wm["focus_follows_mouse"], true);
        cfg.window_management.click_to_focus =
            read_value<bool>(wm["click_to_focus"], false);
        cfg.window_management.center_floating =
            read_value<bool>(wm["center_floating"], true);
        cfg.window_management.border_width =
            static_cast<float>(read_value<double>(wm["border_width"], 2.0));
        cfg.window_management.animate = read_value<bool>(wm["animate"], true);
        cfg.window_management.animation_duration = static_cast<int>(
            read_value<int64_t>(wm["animation_duration"], 150));

        const auto panel = tbl["panel"];
        const std::string pos = read_value<std::string>(panel["position"], "top");
        if (pos == "bottom") {
            cfg.panel.position = PanelConfig::Position::Bottom;
        } else if (pos == "left") {
            cfg.panel.position = PanelConfig::Position::Left;
        } else if (pos == "right") {
            cfg.panel.position = PanelConfig::Position::Right;
        } else {
            cfg.panel.position = PanelConfig::Position::Top;
        }
        cfg.panel.height = static_cast<int>(read_value<int64_t>(panel["height"], 32));
        cfg.panel.width = static_cast<int>(read_value<int64_t>(panel["width"], 0));
        cfg.panel.visible = read_value<bool>(panel["visible"], true);
        cfg.panel.auto_hide = read_value<bool>(panel["auto_hide"], false);
        if (auto modules = panel["modules"].as_array()) {
            cfg.panel.modules.clear();
            for (const auto& node : *modules) {
                if (auto value = node.value<std::string>()) {
                    cfg.panel.modules.push_back(*value);
                }
            }
        }

        if (auto apps = tbl["startup"]["applications"].as_array()) {
            for (const auto& node : *apps) {
                if (auto value = node.value<std::string>()) {
                    cfg.startup.applications.push_back(*value);
                }
            }
        }

        const auto anim = tbl["animations"];
        cfg.animations.enabled = read_value<bool>(anim["enabled"], cfg.animations.enabled);
        cfg.animations.duration =
            static_cast<int>(read_value<int64_t>(anim["duration"], 150));
        cfg.animations.easing = read_value<std::string>(anim["easing"], "ease-out");

        return true;
    } catch (const std::exception& e) {
        cfg.errors.push_back("Parse error: " + std::string(e.what()));
        return false;
    }
}

void ConfigManager::apply_defaults(Config& cfg) {
    cfg.general = GeneralConfig{};
    cfg.layout = LayoutConfig{};
    cfg.appearance = AppearanceConfig{};
    cfg.keybindings = KeybindingConfig{};
    cfg.input = InputConfig{};
    cfg.monitors = MonitorConfig{};
    cfg.workspaces = WorkspaceConfig{};
    cfg.window_management = WindowManagementConfig{};
    cfg.panel = PanelConfig{};
    cfg.startup = StartupConfig{};
    cfg.animations = AnimationConfig{};
}

Color ConfigManager::parse_color(const toml::node& node, const Color& default_color) {
    if (auto str = node.as_string()) {
        if (auto color = Color::try_from_hex(str->get())) {
            return *color;
        }
    }
    return default_color;
}

void ConfigManager::on_change(ChangeCallback cb) {
    change_callbacks_.push_back(std::move(cb));
}

}  // namespace silenwm
