#include "silenwm/common/config.hpp"

#include <cerrno>
#include <charconv>
#include <cstring>
#include <fcntl.h>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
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
    unsigned rgb;
    const auto* end = clean.data() + clean.size();
    const auto parsed = std::from_chars(clean.data(), end, rgb, 16);
    if (parsed.ec != std::errc{} || parsed.ptr != end) return std::nullopt;
    return Color{static_cast<float>((rgb >> 16) & 255) / 255.0f,
                 static_cast<float>((rgb >> 8) & 255) / 255.0f,
                 static_cast<float>(rgb & 255) / 255.0f, 1.0f};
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
    if (const char* env = std::getenv("SILENWM_CONFIG"); env && *env) {
        paths.emplace_back(env);
    }
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && std::filesystem::path(xdg).is_absolute()) {
        paths.emplace_back(std::filesystem::path(xdg) / "silenwm" / "config.toml");
    }
    if (const char* home = std::getenv("HOME"); home && std::filesystem::path(home).is_absolute()) {
        paths.emplace_back(std::filesystem::path(home) / ".config" / "silenwm" / "config.toml");
    }
    paths.emplace_back("/etc/silenwm/config.toml");
    return paths;
}

bool ConfigManager::load() {
    for (const auto& path : default_config_paths()) {
        if (!std::filesystem::exists(path)) continue;
        const bool shared = path == "/etc/silenwm/config.toml" && path != user_config_path();
        if (shared ? initialize_from(path) : load_from(path)) return true;
        // Keep the original file available for repair and keep watching it.
        config_ = Config{};
        apply_defaults(config_);
        config_.valid = false;
        config_.config_path = path;
        last_loaded_path_ = path;
        LOG_WARN("Using safe session defaults until the configuration is repaired");
        return true;
    }
    if (const char* defaults = std::getenv("SILENWM_DEFAULT_CONFIG"); defaults && *defaults &&
        std::filesystem::exists(defaults)) return initialize_from(defaults);
    LOG_INFO("No configuration file found, using defaults");
    apply_defaults(config_);
    config_.valid = true;
    config_.config_path = user_config_path();
    save(config_.config_path);
    return true;
}

bool ConfigManager::initialize_from(const std::filesystem::path& path) {
    if (!load_from(path)) return false;
    config_.config_path = user_config_path();
    last_loaded_path_ = config_.config_path;
    try {
        const auto table = toml::parse_file(path.string());
        std::string error;
        if (!commit(table, config_, error)) LOG_WARN("Could not initialize user configuration: {}", error);
    } catch (const std::exception& error) {
        LOG_WARN("Could not copy default configuration: {}", error.what());
    }
    return true;
}

std::filesystem::path ConfigManager::user_config_path() {
    if (const char* env = std::getenv("SILENWM_CONFIG"); env && *env) {
        return env;
    }
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && std::filesystem::path(xdg).is_absolute()) {
        return std::filesystem::path(xdg) / "silenwm" / "config.toml";
    }
    if (const char* home = std::getenv("HOME"); home && std::filesystem::path(home).is_absolute()) {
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

toml::table ConfigManager::serialize(const Config& cfg) {
    toml::table tbl;
    tbl.insert("general", toml::table{{"name", cfg.general.name}});

    toml::table layout_tbl;
    layout_tbl.insert("mode", cfg.layout.mode);
    layout_tbl.insert("master_ratio", cfg.layout.master_ratio);
    layout_tbl.insert("outer_gap", cfg.layout.outer_gap);
    layout_tbl.insert("inner_gap", cfg.layout.inner_gap);
    tbl.insert("layout", std::move(layout_tbl));

    toml::table app_tbl;
    app_tbl.insert("border_width", cfg.appearance.border_width);
    for (const auto& [key, member] : appearance_colors) app_tbl.insert(key, (cfg.appearance.*member).to_hex());
    app_tbl.insert("inactive_border_width", cfg.appearance.inactive_border_width);
    app_tbl.insert("font_family", cfg.appearance.font_family);
    app_tbl.insert("monospace", cfg.appearance.monospace);
    app_tbl.insert("icon_theme", cfg.appearance.icon_theme);
    app_tbl.insert("cursor_theme", cfg.appearance.cursor_theme);
    app_tbl.insert("cursor_size", cfg.appearance.cursor_size);
    app_tbl.insert("font_size", cfg.appearance.font_size);
    app_tbl.insert("panel_font_size", cfg.appearance.panel_font_size);
    app_tbl.insert("settings_font_size", cfg.appearance.settings_font_size);
    toml::table output_wallpapers;
    for (const auto& [name, path] : cfg.appearance.output_wallpapers) output_wallpapers.insert(name, path);
    app_tbl.insert("output_wallpapers", std::move(output_wallpapers));
    app_tbl.insert("wallpaper", cfg.appearance.wallpaper);
    app_tbl.insert("wallpaper_mode", cfg.appearance.wallpaper_mode);
    tbl.insert("appearance", std::move(app_tbl));

    toml::table kb_tbl;
    const auto& kb = cfg.keybindings;
    kb_tbl.insert("terminal", kb.terminal);
    kb_tbl.insert("launcher", kb.launcher);
    kb_tbl.insert("switcher", kb.switcher);
    kb_tbl.insert("screenshot", kb.screenshot);
    kb_tbl.insert("workspace_next", kb.workspace_next);
    kb_tbl.insert("workspace_previous", kb.workspace_previous);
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
    kb_tbl.insert("resize_left", kb.resize_left);
    kb_tbl.insert("resize_down", kb.resize_down);
    kb_tbl.insert("resize_up", kb.resize_up);
    kb_tbl.insert("resize_right", kb.resize_right);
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
    kb_tbl.insert("lock_screen", kb.lock_screen);
    toml::table custom;
    for (const auto& [shortcut, command] : kb.custom) custom.insert(shortcut, command);
    kb_tbl.insert("custom", std::move(custom));
    kb_tbl.insert("quit", kb.quit);
    tbl.insert("keybindings", std::move(kb_tbl));

    toml::table input_tbl;
    toml::table kb_cfg;
    kb_cfg.insert("rules", cfg.input.keyboard.rules);
    kb_cfg.insert("model", cfg.input.keyboard.model);
    kb_cfg.insert("layout", cfg.input.keyboard.layout);
    kb_cfg.insert("variant", cfg.input.keyboard.variant);
    kb_cfg.insert("options", cfg.input.keyboard.options);
    kb_cfg.insert("repeat_rate", cfg.input.keyboard.repeat_rate);
    kb_cfg.insert("repeat_delay", cfg.input.keyboard.repeat_delay);
    input_tbl.insert("keyboard", std::move(kb_cfg));
    toml::table mouse_cfg;
    mouse_cfg.insert("sensitivity", cfg.input.mouse.sensitivity);
    mouse_cfg.insert("acceleration", cfg.input.mouse.acceleration);
    mouse_cfg.insert("natural_scrolling", cfg.input.mouse.natural_scrolling);
    mouse_cfg.insert("tap_to_click", cfg.input.mouse.tap_to_click);
    mouse_cfg.insert("tap_drag", cfg.input.mouse.tap_drag);
    mouse_cfg.insert("disable_while_typing", cfg.input.mouse.disable_while_typing);
    mouse_cfg.insert("middle_emulation", cfg.input.mouse.middle_emulation);
    mouse_cfg.insert("scroll_method", cfg.input.mouse.scroll_method);
    mouse_cfg.insert("left_handed", cfg.input.mouse.left_handed);
    mouse_cfg.insert("touchpad_enabled", cfg.input.mouse.touchpad_enabled);
    mouse_cfg.insert("acceleration_profile", cfg.input.mouse.acceleration_profile);
    input_tbl.insert("mouse", std::move(mouse_cfg));
    tbl.insert("input", std::move(input_tbl));

    toml::table monitors_tbl;
    toml::array rules_arr;
    for (const auto& rule : cfg.monitors.rules) {
        toml::table r;
        r.insert("name", rule.name);
        if (!rule.identity.empty()) r.insert("identity", rule.identity);
        r.insert("x", rule.x);
        r.insert("y", rule.y);
        r.insert("width", rule.width);
        r.insert("height", rule.height);
        r.insert("refresh_mhz", rule.refresh_rate);
        r.insert("scale", rule.scale);
        r.insert("transform", rule.transform);
        r.insert("enabled", rule.enabled);
        r.insert("primary", rule.primary);
        if (rule.adaptive_sync) r.insert("adaptive_sync", *rule.adaptive_sync);
        rules_arr.push_back(std::move(r));
    }
    monitors_tbl.insert("rules", std::move(rules_arr));
    tbl.insert("monitors", std::move(monitors_tbl));

    toml::table ws_tbl;
    ws_tbl.insert("count", cfg.workspaces.count);
    ws_tbl.insert("wrap", cfg.workspaces.wrap);
    ws_tbl.insert("default_workspace", cfg.workspaces.default_workspace);
    toml::array names;
    for (const auto& name : cfg.workspaces.names) names.push_back(name);
    ws_tbl.insert("names", std::move(names));
    ws_tbl.insert("per_monitor", cfg.workspaces.per_monitor);
    ws_tbl.insert("persistent", cfg.workspaces.persistent);
    tbl.insert("workspaces", std::move(ws_tbl));

    toml::table wm_tbl;
    wm_tbl.insert("focus_follows_mouse", cfg.window_management.focus_follows_mouse);
    wm_tbl.insert("click_to_focus", cfg.window_management.click_to_focus);
    wm_tbl.insert("center_floating", cfg.window_management.center_floating);
    wm_tbl.insert("focus_wrap", cfg.window_management.focus_wrap);
    wm_tbl.insert("floating_width", cfg.window_management.floating_width);
    wm_tbl.insert("floating_height", cfg.window_management.floating_height);
    wm_tbl.insert("snap_distance", cfg.window_management.snap_distance);
    wm_tbl.insert("border_width", cfg.window_management.border_width);
    wm_tbl.insert("animate", cfg.window_management.animate);
    wm_tbl.insert("animation_duration", cfg.window_management.animation_duration);
    tbl.insert("window_management", std::move(wm_tbl));
    toml::array window_rules;
    for (const auto& rule : cfg.window_rules) {
        toml::table item{{"match", rule.match}, {"pattern", rule.pattern}, {"placement", rule.placement},
            {"output", rule.output}, {"workspace", rule.workspace}, {"width", rule.width}, {"height", rule.height},
            {"fullscreen", rule.fullscreen}, {"ignore_focus", rule.ignore_focus}};
        if (rule.x) item.insert("x", *rule.x);
        if (rule.y) item.insert("y", *rule.y);
        window_rules.push_back(std::move(item));
    }
    tbl.insert("window_rules", toml::table{{"rules", std::move(window_rules)}});

    toml::table panel_tbl;
    panel_tbl.insert("position", cfg.panel.position == PanelConfig::Position::Top ? "top" :
                     cfg.panel.position == PanelConfig::Position::Bottom ? "bottom" :
                     cfg.panel.position == PanelConfig::Position::Left ? "left" : "right");
    panel_tbl.insert("height", cfg.panel.height);
    panel_tbl.insert("opacity", cfg.panel.opacity);
    panel_tbl.insert("width", cfg.panel.width);
    panel_tbl.insert("visible", cfg.panel.visible);
    panel_tbl.insert("all_outputs", cfg.panel.all_outputs);
    panel_tbl.insert("output", cfg.panel.output);
    panel_tbl.insert("auto_hide", cfg.panel.auto_hide);
    panel_tbl.insert("show_empty_workspaces", cfg.panel.show_empty_workspaces);
    panel_tbl.insert("show_date", cfg.panel.show_date);
    panel_tbl.insert("date_format", cfg.panel.date_format);
    panel_tbl.insert("clock_format", cfg.panel.clock_format);
    panel_tbl.insert("workspace_style", cfg.panel.workspace_style);
    panel_tbl.insert("show_window_title", cfg.panel.show_window_title);
    toml::array modules;
    for (const auto& mod : cfg.panel.modules) {
        modules.push_back(mod);
    }
    panel_tbl.insert("modules", std::move(modules));
    tbl.insert("panel", std::move(panel_tbl));

    toml::array pins;
    for (const auto& app : cfg.dock.pinned_apps) pins.push_back(app);
    tbl.insert("dock", toml::table{{"visible", cfg.dock.visible}, {"reserve", cfg.dock.reserve}, {"all_outputs", cfg.dock.all_outputs}, {"auto_hide", cfg.dock.auto_hide}, {"opacity", cfg.dock.opacity}, {"radius", cfg.dock.radius},
                                   {"spacing", cfg.dock.spacing}, {"indicator", cfg.dock.indicator},
                                   {"position", cfg.dock.position}, {"icon_size", cfg.dock.icon_size},
                                   {"pinned_apps", std::move(pins)}});

    toml::table startup_tbl;
    toml::array apps;
    for (const auto& app : cfg.startup.applications) {
        apps.push_back(app);
    }
    startup_tbl.insert("applications", std::move(apps));
    toml::array disabled;
    for (const auto& app : cfg.startup.disabled) disabled.push_back(app);
    startup_tbl.insert("disabled", std::move(disabled));
    toml::table delays;
    for (const auto& [command, delay] : cfg.startup.delays) delays.insert(command, delay);
    startup_tbl.insert("delays", std::move(delays));
    tbl.insert("startup", std::move(startup_tbl));

    toml::table anim_tbl;
    anim_tbl.insert("enabled", cfg.animations.enabled);
    anim_tbl.insert("shell", cfg.animations.shell);
    anim_tbl.insert("duration", cfg.animations.duration);
    anim_tbl.insert("easing", cfg.animations.easing);
    tbl.insert("animations", std::move(anim_tbl));
    tbl.insert("screenshots", toml::table{{"clipboard", cfg.screenshots.clipboard},
        {"save", cfg.screenshots.save}, {"directory", cfg.screenshots.directory},
        {"notification", cfg.screenshots.notification}, {"sound", cfg.screenshots.sound},
        {"filename", cfg.screenshots.filename}});
    tbl.insert("notifications", toml::table{{"visible", cfg.notifications.visible},
        {"do_not_disturb", cfg.notifications.do_not_disturb}, {"timeout", cfg.notifications.timeout},
        {"position", cfg.notifications.position}});

    return tbl;
}

bool ConfigManager::parse(const toml::table& table, Config& candidate) {
    candidate = Config{};
    apply_defaults(candidate);
    if (!parse_toml(table, candidate)) return false;
    validate(candidate);
    candidate.valid = candidate.errors.empty();
    return candidate.valid;
}

bool ConfigManager::commit(const toml::table& table, Config candidate, std::string& error) {
    try {
        auto target = candidate.config_path;
        if (target.empty()) throw std::runtime_error("No writable configuration path");
        if (std::filesystem::is_symlink(target)) target = std::filesystem::canonical(target);
        if (!target.parent_path().empty()) std::filesystem::create_directories(target.parent_path());
        std::ostringstream encoded;
        encoded << table << '\n';
        const auto contents = encoded.str();
        auto temporary = target.string() + ".XXXXXX";
        const int fd = mkstemp(temporary.data());
        if (fd < 0) throw std::runtime_error(std::strerror(errno));
        std::size_t written = 0;
        while (written < contents.size()) {
            const auto count = write(fd, contents.data() + written, contents.size() - written);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) break;
            written += static_cast<std::size_t>(count);
        }
        const bool synced = written == contents.size() && fsync(fd) == 0;
        const bool closed = close(fd) == 0;
        if (!synced || !closed || rename(temporary.c_str(), target.c_str()) != 0) {
            unlink(temporary.c_str());
            throw std::runtime_error("Could not atomically write " + target.string());
        }
        const auto parent = target.parent_path().empty() ? std::filesystem::path(".") : target.parent_path();
        const int directory_fd = open(parent.c_str(), O_RDONLY | O_CLOEXEC | O_DIRECTORY);
        if (directory_fd < 0 || fsync(directory_fd) < 0)
            LOG_WARN("Could not sync configuration directory {}", parent.string());
        if (directory_fd >= 0) close(directory_fd);
        last_loaded_path_ = candidate.config_path;
        config_ = std::move(candidate);
        for (const auto& cb : change_callbacks_) cb(config_);
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

bool ConfigManager::save(const std::filesystem::path& path) {
    auto candidate = config_;
    if (!path.empty()) candidate.config_path = path;
    if (candidate.config_path.empty()) candidate.config_path = user_config_path();
    std::string error;
    if (commit(serialize(candidate), candidate, error)) return true;
    LOG_ERROR("Failed to save configuration: {}", error);
    return false;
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
    cfg.workspaces.default_workspace = std::clamp(cfg.workspaces.default_workspace, 1, cfg.workspaces.count);
    if (cfg.panel.height < 16 || cfg.panel.height > 200) {
        cfg.warnings.push_back("panel height outside 16..200, clamping");
        cfg.panel.height = std::clamp(cfg.panel.height, 16, 200);
    }
    cfg.window_management.animation_duration =
        std::clamp(cfg.window_management.animation_duration, 0, 2000);
    cfg.animations.duration = std::clamp(cfg.animations.duration, 0, 2000);
    auto& profile = cfg.input.mouse.acceleration_profile;
    if (profile != "default" && profile != "flat" && profile != "adaptive") {
        cfg.warnings.push_back("Unknown pointer acceleration profile, using flat");
        profile = "flat";
    }
}

bool ConfigManager::parse_toml(const toml::table& tbl, Config& cfg) {
    try {
        cfg.general.name = read_value<std::string>(tbl["general"]["name"], "SilenWM");
        cfg.layout.mode = read_value<std::string>(tbl["layout"]["mode"], "tiling");
        cfg.layout.master_ratio =
            read_value<double>(tbl["layout"]["master_ratio"], 0.60);
        cfg.layout.master_ratio = static_cast<float>(cfg.layout.master_ratio);
        cfg.layout.outer_gap = static_cast<uint32_t>(std::clamp<int64_t>(
            read_value<int64_t>(tbl["layout"]["outer_gap"], cfg.layout.outer_gap), 0, 256));
        cfg.layout.inner_gap = static_cast<uint32_t>(std::clamp<int64_t>(
            read_value<int64_t>(tbl["layout"]["inner_gap"], 6), 0, 256));

        const auto appearance = tbl["appearance"];
        cfg.appearance.border_width = static_cast<uint32_t>(std::clamp<int64_t>(
            read_value<int64_t>(appearance["border_width"], 2), 0, 32));
        for (const auto& [name, member] : appearance_colors)
            cfg.appearance.*member = read_color(appearance[name], cfg.appearance.*member);
        if (!appearance["panel_background"]) cfg.appearance.panel_background = cfg.appearance.surface;
        if (!appearance["settings_background"]) cfg.appearance.settings_background = cfg.appearance.surface;
        cfg.appearance.inactive_border_width = std::clamp<int64_t>(read_value<int64_t>(
            appearance["inactive_border_width"], cfg.appearance.border_width), 0, 32);
        cfg.appearance.font_family = read_value<std::string>(appearance["font_family"], cfg.appearance.font_family);
        cfg.appearance.monospace = read_value<std::string>(appearance["monospace"], cfg.appearance.monospace);
        cfg.appearance.icon_theme = read_value<std::string>(appearance["icon_theme"], "");
        cfg.appearance.cursor_theme = read_value<std::string>(appearance["cursor_theme"], "");
        cfg.appearance.cursor_size = std::clamp<int64_t>(read_value<int64_t>(appearance["cursor_size"], 24), 12, 96);
        cfg.appearance.font_size = std::clamp<int64_t>(read_value<int64_t>(appearance["font_size"], 12), 9, 20);
        for (const auto& [key, member] : {std::pair{"panel_font_size", &AppearanceConfig::panel_font_size},
                                         std::pair{"settings_font_size", &AppearanceConfig::settings_font_size}}) {
            const auto size = read_value<int64_t>(appearance[key], 0);
            cfg.appearance.*member = size == 0 ? 0 : std::clamp<int64_t>(size, 9, 24);
        }
        if (auto wallpapers = appearance["output_wallpapers"].as_table()) {
            for (const auto& [output, value] : *wallpapers) {
                if (auto path = value.value<std::string>()) cfg.appearance.output_wallpapers.emplace(output.str(), *path);
            }
        }
        cfg.appearance.wallpaper =
            read_value<std::string>(appearance["wallpaper"], "");
        cfg.appearance.wallpaper_mode =
            read_value<std::string>(appearance["wallpaper_mode"], "fill");

        const auto kb = tbl["keybindings"];
        cfg.keybindings.terminal = read_value<std::string>(kb["terminal"], "Super+Return");
        cfg.keybindings.launcher = read_value<std::string>(kb["launcher"], "Super+Space");
        cfg.keybindings.switcher = read_value<std::string>(kb["switcher"], cfg.keybindings.switcher);
        cfg.keybindings.screenshot = read_value<std::string>(kb["screenshot"], cfg.keybindings.screenshot);
        cfg.keybindings.workspace_next = read_value<std::string>(kb["workspace_next"], "");
        cfg.keybindings.workspace_previous = read_value<std::string>(kb["workspace_previous"], "");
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
        cfg.keybindings.resize_left = read_value<std::string>(kb["resize_left"], cfg.keybindings.resize_left);
        cfg.keybindings.resize_down = read_value<std::string>(kb["resize_down"], cfg.keybindings.resize_down);
        cfg.keybindings.resize_up = read_value<std::string>(kb["resize_up"], cfg.keybindings.resize_up);
        cfg.keybindings.resize_right = read_value<std::string>(kb["resize_right"], cfg.keybindings.resize_right);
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
            read_value<std::string>(kb["terminal_command"], cfg.keybindings.terminal_command);
        cfg.keybindings.launcher_command =
            read_value<std::string>(kb["launcher_command"], cfg.keybindings.launcher_command);
        if (cfg.keybindings.launcher_command == "silen-launcher")
            cfg.keybindings.launcher_command = "nocturne-launcher";
        cfg.keybindings.settings_command =
            read_value<std::string>(kb["settings_command"], "silen-settings");
        cfg.keybindings.lock_command =
            read_value<std::string>(kb["lock_command"], "silen-lock");
        if (auto custom = kb["custom"].as_table()) {
            for (const auto& [shortcut, value] : *custom) {
                if (auto command = value.value<std::string>()) cfg.keybindings.custom.emplace(shortcut.str(), *command);
            }
        }
        cfg.keybindings.quit = read_value<std::string>(kb["quit"], "Super+Shift+E");

        const auto input = tbl["input"];
        cfg.input.keyboard.rules =
            read_value<std::string>(input["keyboard"]["rules"], cfg.input.keyboard.rules);
        cfg.input.keyboard.model =
            read_value<std::string>(input["keyboard"]["model"], cfg.input.keyboard.model);
        cfg.input.keyboard.layout =
            read_value<std::string>(input["keyboard"]["layout"], "us");
        cfg.input.keyboard.variant =
            read_value<std::string>(input["keyboard"]["variant"], "");
        cfg.input.keyboard.options =
            read_value<std::string>(input["keyboard"]["options"], "");
        cfg.input.keyboard.repeat_rate =
            std::clamp<int64_t>(read_value<int64_t>(input["keyboard"]["repeat_rate"], 25), 0, 1000);
        cfg.input.keyboard.repeat_delay =
            std::clamp<int64_t>(read_value<int64_t>(input["keyboard"]["repeat_delay"], 200), 0, 10000);
        cfg.input.mouse.sensitivity =
            read_value<double>(input["mouse"]["sensitivity"], 1.0);
        cfg.input.mouse.acceleration =
            read_value<double>(input["mouse"]["acceleration"], 1.0);
        cfg.input.mouse.natural_scrolling =
            read_value<bool>(input["mouse"]["natural_scrolling"], false);
        cfg.input.mouse.left_handed = read_value<bool>(input["mouse"]["left_handed"], false);
        cfg.input.mouse.touchpad_enabled = read_value<bool>(input["mouse"]["touchpad_enabled"], true);
        cfg.input.mouse.acceleration_profile = read_value<std::string>(
            input["mouse"]["acceleration_profile"], cfg.input.mouse.acceleration_profile);
        cfg.input.mouse.tap_drag = read_value<bool>(input["mouse"]["tap_drag"], true);
        cfg.input.mouse.disable_while_typing = read_value<bool>(input["mouse"]["disable_while_typing"], true);
        cfg.input.mouse.middle_emulation = read_value<bool>(input["mouse"]["middle_emulation"], false);
        cfg.input.mouse.scroll_method = read_value<std::string>(input["mouse"]["scroll_method"], "default");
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
                rule.identity = read_value<std::string>(rt["identity"], "");
                rule.x = std::clamp<int64_t>(read_value<int64_t>(rt["x"], 0), -32768, 32767);
                rule.y = std::clamp<int64_t>(read_value<int64_t>(rt["y"], 0), -32768, 32767);
                rule.width = std::clamp<int64_t>(read_value<int64_t>(rt["width"], 0), 0, 32767);
                rule.height = std::clamp<int64_t>(read_value<int64_t>(rt["height"], 0), 0, 32767);
                rule.refresh_rate =
                    static_cast<int>(std::clamp<int64_t>(read_value<int64_t>(rt["refresh_mhz"],
                    std::clamp<int64_t>(read_value<int64_t>(rt["refresh_rate"], 0), 0, 1000) * 1000), 0, 1000000));
                const auto scale = read_value<double>(rt["scale"], 1.0);
                rule.scale = std::isfinite(scale) ? std::clamp(scale, 0.5, 4.0) : 1.0;
                rule.transform = std::clamp<int64_t>(read_value<int64_t>(rt["transform"], 0), 0, 7);
                rule.enabled = read_value<bool>(rt["enabled"], true);
                rule.primary = read_value<bool>(rt["primary"], false);
                rule.adaptive_sync = rt["adaptive_sync"].value<bool>();
            }
        }

        cfg.workspaces.count = static_cast<int>(
            read_value<int64_t>(tbl["workspaces"]["count"], 9));
        cfg.workspaces.wrap = read_value<bool>(tbl["workspaces"]["wrap"], true);
        cfg.workspaces.default_workspace = std::clamp<int64_t>(
            read_value<int64_t>(tbl["workspaces"]["default_workspace"], 1), 1, 32);
        if (const auto* names = tbl["workspaces"]["names"].as_array()) {
            for (const auto& item : *names) {
                if (cfg.workspaces.names.size() >= 32) break;
                cfg.workspaces.names.push_back(item.value_or(std::string{}));
            }
        }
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
        cfg.window_management.focus_wrap = read_value<bool>(wm["focus_wrap"], false);
        cfg.window_management.floating_width = std::clamp<int64_t>(read_value<int64_t>(wm["floating_width"], 0), 0, 16384);
        cfg.window_management.floating_height = std::clamp<int64_t>(read_value<int64_t>(wm["floating_height"], 0), 0, 16384);
        cfg.window_management.snap_distance = std::clamp<int64_t>(read_value<int64_t>(wm["snap_distance"], 0), 0, 64);
        cfg.window_management.border_width =
            static_cast<float>(read_value<double>(wm["border_width"], 2.0));
        cfg.window_management.animate = read_value<bool>(wm["animate"], cfg.window_management.animate);
        cfg.window_management.animation_duration = static_cast<int>(
            read_value<int64_t>(wm["animation_duration"], 150));

        if (auto* rules = tbl["window_rules"]["rules"].as_array()) {
            for (const auto& entry : *rules) {
                if (cfg.window_rules.size() >= 48) break;
                const auto* item = entry.as_table();
                if (!item) continue;
                WindowRule rule;
                rule.match = (*item)["match"].value_or(std::string("app_id"));
                rule.pattern = (*item)["pattern"].value_or(std::string{});
                if (rule.pattern.empty() || (rule.match != "app_id" && rule.match != "class" && rule.match != "title")) continue;
                rule.placement = (*item)["placement"].value_or(std::string("default"));
                rule.output = (*item)["output"].value_or(std::string{});
                rule.workspace = std::clamp<int64_t>((*item)["workspace"].value_or(int64_t{0}), 0, 32);
                rule.width = std::clamp<int64_t>((*item)["width"].value_or(int64_t{0}), 0, 16384);
                rule.height = std::clamp<int64_t>((*item)["height"].value_or(int64_t{0}), 0, 16384);
                rule.x = (*item)["x"].value<int>();
                rule.y = (*item)["y"].value<int>();
                rule.fullscreen = (*item)["fullscreen"].value_or(false);
                rule.ignore_focus = (*item)["ignore_focus"].value_or(false);
                cfg.window_rules.push_back(std::move(rule));
            }
        }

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
        cfg.panel.opacity = std::clamp<int64_t>(read_value<int64_t>(panel["opacity"], 100), 25, 100);
        cfg.panel.height = static_cast<int>(read_value<int64_t>(panel["height"], cfg.panel.height));
        cfg.panel.width = static_cast<int>(read_value<int64_t>(panel["width"], 0));
        cfg.panel.visible = read_value<bool>(panel["visible"], true);
        cfg.panel.all_outputs = read_value<bool>(panel["all_outputs"], true);
        cfg.panel.output = read_value<std::string>(panel["output"], "");
        cfg.panel.auto_hide = read_value<bool>(panel["auto_hide"], false);
        cfg.panel.show_empty_workspaces = read_value<bool>(panel["show_empty_workspaces"], false);
        cfg.panel.show_date = read_value<bool>(panel["show_date"], true);
        cfg.panel.date_format = read_value<std::string>(panel["date_format"], cfg.panel.date_format);
        cfg.panel.clock_format = read_value<std::string>(panel["clock_format"], "HH:mm");
        cfg.panel.workspace_style = read_value<std::string>(panel["workspace_style"], "filled");
        cfg.panel.show_window_title = read_value<bool>(panel["show_window_title"], cfg.panel.show_window_title);
        if (auto modules = panel["modules"].as_array()) {
            cfg.panel.modules.clear();
            for (const auto& node : *modules) {
                if (auto value = node.value<std::string>()) {
                    cfg.panel.modules.push_back(*value);
                }
            }
        }

        const auto dock = tbl["dock"];
        cfg.dock.position = read_value<std::string>(dock["position"], "left") == "right" ? "right" : "left";
        cfg.dock.icon_size = std::clamp<int64_t>(read_value<int64_t>(dock["icon_size"], 28), 16, 40);
        cfg.dock.all_outputs = read_value<bool>(dock["all_outputs"], false);
        cfg.dock.reserve = read_value<bool>(dock["reserve"], true);
        cfg.dock.opacity = std::clamp<int64_t>(read_value<int64_t>(dock["opacity"], 100), 25, 100);
        cfg.dock.radius = std::clamp<int64_t>(read_value<int64_t>(dock["radius"], 3), 0, 12);
        cfg.dock.spacing = std::clamp<int64_t>(read_value<int64_t>(dock["spacing"], 12), 4, 24);
        cfg.dock.indicator = read_value<std::string>(dock["indicator"], "dots");
        cfg.dock.visible = read_value<bool>(dock["visible"], cfg.dock.visible);
        cfg.dock.auto_hide = read_value<bool>(dock["auto_hide"], cfg.dock.auto_hide);
        if (auto pins = dock["pinned_apps"].as_array()) {
            for (const auto& node : *pins) {
                if (auto id = node.value<std::string>(); id && !id->empty()) cfg.dock.pinned_apps.push_back(*id);
            }
        }

        if (auto apps = tbl["startup"]["applications"].as_array()) {
            cfg.startup.applications.clear();
            for (const auto& node : *apps) {
                if (auto value = node.value<std::string>()) {
                    cfg.startup.applications.push_back(*value);
                }
            }
        }

        if (auto apps = tbl["startup"]["disabled"].as_array()) {
            for (const auto& node : *apps) {
                if (auto value = node.value<std::string>()) cfg.startup.disabled.push_back(*value);
            }
        }

        if (const auto* delays = tbl["startup"]["delays"].as_table()) {
            for (const auto& [command, delay] : *delays)
                if (auto seconds = delay.value<int>()) cfg.startup.delays.emplace(command.str(), std::clamp(*seconds, 0, 300));
        }

        const auto notices = tbl["notifications"];
        cfg.notifications.visible = read_value<bool>(notices["visible"], true);
        cfg.notifications.do_not_disturb = read_value<bool>(notices["do_not_disturb"], false);
        cfg.notifications.timeout = std::clamp<int64_t>(read_value<int64_t>(notices["timeout"], 5000), 1000, 30000);
        cfg.notifications.position = read_value<std::string>(notices["position"], "top-right");

        const auto shots = tbl["screenshots"];
        cfg.screenshots.notification = read_value<bool>(shots["notification"], false);
        cfg.screenshots.sound = read_value<bool>(shots["sound"], false);
        cfg.screenshots.clipboard = read_value<bool>(shots["clipboard"], true);
        cfg.screenshots.save = read_value<bool>(shots["save"], false);
        cfg.screenshots.directory = read_value<std::string>(shots["directory"], "");
        cfg.screenshots.filename = read_value<std::string>(shots["filename"], cfg.screenshots.filename);

        const auto anim = tbl["animations"];
        cfg.animations.enabled = read_value<bool>(anim["enabled"], cfg.window_management.animate);
        cfg.animations.shell = read_value<bool>(anim["shell"], cfg.animations.shell);
        cfg.animations.duration =
            static_cast<int>(read_value<int64_t>(anim["duration"], cfg.window_management.animation_duration));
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
    cfg.dock = DockConfig{};
    cfg.startup = StartupConfig{};
#if SILENWM_HAS_SHELL
    cfg.startup.applications.emplace_back("silen-panel");
#endif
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
