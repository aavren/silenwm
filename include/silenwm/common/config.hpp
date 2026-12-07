#pragma once

#include <toml++/toml.hpp>
#include <string>
#include <optional>
#include <filesystem>
#include <vector>
#include <unordered_map>
#include <functional>

namespace silenwm {

struct Color {
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;

    constexpr Color() = default;
    constexpr Color(float r_, float g_, float b_, float a_ = 1.0f) : r(r_), g(g_), b(b_), a(a_) {}

    static Color from_hex(const std::string& hex);
    static std::optional<Color> try_from_hex(const std::string& hex);
    std::string to_hex() const;
};

struct GeneralConfig {
    std::string name = "SilenWM";
};

struct LayoutConfig {
    std::string mode = "tiling";  // "tiling", "vertical", "grid", "monocle", "floating"
    float master_ratio = 0.60f;
    uint32_t outer_gap = 8;
    uint32_t inner_gap = 6;
};

struct AppearanceConfig {
    uint32_t border_width = 2;
    Color focused_border = Color::from_hex("#7292B2");
    Color unfocused_border = Color::from_hex("#48525E");
    Color background = Color::from_hex("#14171B");
    Color surface = Color::from_hex("#1D2228");
    Color accent = Color::from_hex("#7292B2");
    Color primary_text = Color::from_hex("#C5CEDB");
    Color secondary_text = Color::from_hex("#48525E");
    std::string wallpaper = "";
    std::string wallpaper_mode = "fill"; // fill, fit, stretch, center
};

struct KeybindingConfig {
    std::string terminal = "Super+Return";
    std::string launcher = "Super+Space";
    std::string close_window = "Super+Q";
    std::string toggle_floating = "Super+V";
    std::string toggle_fullscreen = "Super+F";
    std::string focus_left = "Super+H";
    std::string focus_down = "Super+J";
    std::string focus_up = "Super+K";
    std::string focus_right = "Super+L";
    std::string move_left = "Super+Shift+H";
    std::string move_down = "Super+Shift+J";
    std::string move_up = "Super+Shift+K";
    std::string move_right = "Super+Shift+L";
    std::string workspace_1 = "Super+1";
    std::string workspace_2 = "Super+2";
    std::string workspace_3 = "Super+3";
    std::string workspace_4 = "Super+4";
    std::string workspace_5 = "Super+5";
    std::string workspace_6 = "Super+6";
    std::string workspace_7 = "Super+7";
    std::string workspace_8 = "Super+8";
    std::string workspace_9 = "Super+9";
    std::string move_to_workspace_1 = "Super+Shift+1";
    std::string move_to_workspace_2 = "Super+Shift+2";
    std::string move_to_workspace_3 = "Super+Shift+3";
    std::string move_to_workspace_4 = "Super+Shift+4";
    std::string move_to_workspace_5 = "Super+Shift+5";
    std::string move_to_workspace_6 = "Super+Shift+6";
    std::string move_to_workspace_7 = "Super+Shift+7";
    std::string move_to_workspace_8 = "Super+Shift+8";
    std::string move_to_workspace_9 = "Super+Shift+9";
    std::string open_settings = "Super+I";
    std::string reload_config = "Super+Shift+R";
    std::string terminal_command = "foot";
    std::string launcher_command = "silen-launcher";
    std::string settings_command = "silen-settings";
    std::string lock_command = "silen-lock";
    std::string lock_screen = "Super+Escape";
    std::string quit = "Super+Shift+E";
};

struct InputConfig {
    struct KeyboardConfig {
        std::string rules = "";
        std::string model = "";
        std::string layout = "us";
        std::string variant = "";
        std::string options = "";
        int repeat_rate = 25;
        int repeat_delay = 200;
    } keyboard;

    struct MouseConfig {
        double sensitivity = 1.0;
        double acceleration = 1.0;
        bool natural_scrolling = false;
        bool tap_to_click = true;
    } mouse;
};

struct MonitorConfig {
    struct MonitorRule {
        std::string name;
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        int refresh_rate = 0;
        float scale = 1.0f;
        int transform = 0;  // wl_output_transform
        bool enabled = true;
        bool primary = false;
    };
    std::vector<MonitorRule> rules;
};

struct WorkspaceConfig {
    int count = 9;
    bool per_monitor = true;
    bool persistent = false;
};

struct WindowManagementConfig {
    bool focus_follows_mouse = true;
    bool click_to_focus = false;
    bool center_floating = true;
    float border_width = 2.0f;
    bool animate = true;
    int animation_duration = 150;  // ms
};

struct PanelConfig {
    enum class Position { Top, Bottom, Left, Right };
    Position position = Position::Top;
    int height = 32;
    int width = 0;  // 0 = full width
    bool visible = true;
    bool auto_hide = false;
    std::vector<std::string> modules = {
        "launcher", "workspaces", "tasks", "tray", "network", "audio", "battery", "clock", "notifications", "power"
    };
};

struct StartupConfig {
    std::vector<std::string> applications;
};

struct AnimationConfig {
    bool enabled = false;
    int duration = 150;
    std::string easing = "ease-out";
};

struct Config {
    GeneralConfig general;
    LayoutConfig layout;
    AppearanceConfig appearance;
    KeybindingConfig keybindings;
    InputConfig input;
    MonitorConfig monitors;
    WorkspaceConfig workspaces;
    WindowManagementConfig window_management;
    PanelConfig panel;
    StartupConfig startup;
    AnimationConfig animations;

    // Runtime state
    std::filesystem::path config_path;
    bool valid = true;
    std::vector<std::string> errors;
    std::vector<std::string> warnings;
};

class ConfigManager {
public:
    ConfigManager();
    ~ConfigManager();

    // Load configuration from default paths
    bool load();

    // Path of the per-user configuration file
    static std::filesystem::path user_config_path();

    // Load from specific path
    bool load_from(const std::filesystem::path& path);

    // Get current configuration
    const Config& get() const { return config_; }
    Config& get_mutable() { return config_; }

    // Save configuration to file
    bool save(const std::filesystem::path& path = "");

    // Reload configuration (for live reload)
    bool reload();

    // Validate configuration
    void validate(Config& cfg);

    // Register callback for config changes
    using ChangeCallback = std::function<void(const Config&)>;
    void on_change(ChangeCallback cb);

private:
    Config config_;
    std::vector<ChangeCallback> change_callbacks_;
    std::filesystem::path last_loaded_path_;

    // Default config paths
    static std::vector<std::filesystem::path> default_config_paths();

    // Parse TOML into Config
    bool parse_toml(const toml::table& tbl, Config& cfg);
    void apply_defaults(Config& cfg);
    Color parse_color(const toml::node& node, const Color& default_color);
    std::optional<Color> try_parse_color(const toml::node& node);
};

}  // namespace silenwm
