#pragma once

#include <toml++/toml.hpp>
#include <string>
#include <optional>
#include <filesystem>
#include <vector>
#include <unordered_map>
#include <functional>
#include <map>
#include <array>

namespace silenwm {

struct Color {
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;

    constexpr Color() = default;
    constexpr Color(float r_, float g_, float b_, float a_ = 1.0f) : r(r_), g(g_), b(b_), a(a_) {}

    bool operator==(const Color&) const = default;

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
    uint32_t outer_gap = 6;
    uint32_t inner_gap = 6;
};

struct AppearanceConfig {
    uint32_t border_width = 2;
    uint32_t inactive_border_width = 2;
    Color focused_border = Color::from_hex("#A6ACB4");
    Color unfocused_border = Color::from_hex("#303236");
    Color background = Color::from_hex("#08090A");
    Color surface = Color::from_hex("#0B0C0D");
    Color accent = Color::from_hex("#A6ACB4");
    Color primary_text = Color::from_hex("#E5E7EB");
    Color secondary_text = Color::from_hex("#A0A2A6");
    Color panel_background = Color::from_hex("#0B0C0D");
    Color dock_background = Color::from_hex("#17191B");
    Color menu_background = Color::from_hex("#17191B");
    Color settings_background = Color::from_hex("#0B0C0D");
    Color elevated = Color::from_hex("#17191B");
    Color hover = Color::from_hex("#202225");
    Color selected = Color::from_hex("#292C30");
    Color separator = Color::from_hex("#242629");
    std::string font_family = "sans-serif";
    std::string monospace = "monospace";
    std::string icon_theme;
    std::string cursor_theme;
    int cursor_size = 24;
    int panel_font_size = 0;
    int settings_font_size = 0;
    int font_size = 12;
    std::string wallpaper = "";
    std::string wallpaper_mode = "fill"; // fill, fit, stretch, center
    std::unordered_map<std::string, std::string> output_wallpapers;
    bool operator==(const AppearanceConfig&) const = default;
};

inline constexpr std::pair<const char*, Color AppearanceConfig::*> appearance_colors[] = {
    {"background", &AppearanceConfig::background}, {"surface", &AppearanceConfig::surface},
    {"focused_border", &AppearanceConfig::focused_border}, {"unfocused_border", &AppearanceConfig::unfocused_border},
    {"accent", &AppearanceConfig::accent}, {"primary_text", &AppearanceConfig::primary_text},
    {"secondary_text", &AppearanceConfig::secondary_text}, {"panel_background", &AppearanceConfig::panel_background},
    {"dock_background", &AppearanceConfig::dock_background}, {"menu_background", &AppearanceConfig::menu_background},
    {"settings_background", &AppearanceConfig::settings_background}, {"elevated", &AppearanceConfig::elevated},
    {"hover", &AppearanceConfig::hover}, {"selected", &AppearanceConfig::selected}, {"separator", &AppearanceConfig::separator}
};

struct KeybindingConfig {
    std::string terminal = "Super+Return";
    std::string launcher = "Super+Space";
    std::string switcher = "Super+Tab";
    std::string screenshot = "Super+Shift+S";
    std::string workspace_next;
    std::string workspace_previous;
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
    std::string resize_left = "Super+Ctrl+H";
    std::string resize_down = "Super+Ctrl+J";
    std::string resize_up = "Super+Ctrl+K";
    std::string resize_right = "Super+Ctrl+L";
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
    std::string terminal_command = "auto";
    std::string launcher_command = "nocturne-launcher";
    std::string settings_command = "silen-settings";
    std::string lock_command = "silen-lock";
    std::string lock_screen = "Super+Escape";
    std::map<std::string, std::string> custom;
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
        bool tap_drag = true;
        bool disable_while_typing = true;
        bool middle_emulation = false;
        std::string scroll_method = "default";
        bool left_handed = false;
        bool touchpad_enabled = true;
        std::string acceleration_profile = "flat";
    } mouse;
};

struct MonitorConfig {
    struct MonitorRule {
        std::string name;
        std::string identity;
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        int refresh_rate = 0; // millihertz
        float scale = 1.0f;
        int transform = 0;  // wl_output_transform
        bool enabled = true;
        bool primary = false;
        std::optional<bool> adaptive_sync;
    };
    std::vector<MonitorRule> rules;
};

struct WorkspaceConfig {
    int count = 9;
    int default_workspace = 1;
    bool wrap = true;
    std::vector<std::string> names;
    bool per_monitor = true;
    bool persistent = false;
};

struct WindowRule {
    std::string match = "app_id";
    std::string pattern;
    std::string placement = "default";
    std::string output;
    int workspace = 0;
    int width = 0;
    int height = 0;
    std::optional<int> x, y;
    bool fullscreen = false;
    bool ignore_focus = false;
};

struct WindowManagementConfig {
    bool focus_follows_mouse = true;
    bool click_to_focus = false;
    bool center_floating = true;
    bool focus_wrap = false;
    int floating_width = 0;
    int floating_height = 0;
    int snap_distance = 0;
    float border_width = 2.0f;
    bool animate = false;
    int animation_duration = 150;  // ms
};

struct PanelConfig {
    enum class Position { Top, Bottom, Left, Right };
    Position position = Position::Top;
    static constexpr int defaultHeight = 28;
    int height = defaultHeight;
    int opacity = 100;
    int width = 0;  // 0 = full width
    bool visible = true;
    bool all_outputs = true;  // one bar per display; false uses only `output`
    std::string output;  // display name for the bar when all_outputs is false; empty = default display
    bool auto_hide = false;
    bool show_empty_workspaces = false;
    bool show_window_title = false;
    bool show_date = true;
    std::string date_format = "ddd d MMM";
    std::string clock_format = "HH:mm";
    std::string workspace_style = "filled";
    std::vector<std::string> modules = {
        "workspaces", "clock", "network", "audio", "battery", "tray", "session"
    };
    bool operator==(const PanelConfig&) const = default;
};

struct StartupConfig {
    std::vector<std::string> applications;
    std::vector<std::string> disabled;
    std::map<std::string, int> delays;
};

struct DockConfig {
    bool all_outputs = false;
    bool reserve = true;
    int opacity = 100;
    int radius = 3;
    int spacing = 12;
    std::string indicator = "dots";
    std::string position = "left";
    int icon_size = 28;
    bool visible = true;
    bool auto_hide = false;
    std::vector<std::string> pinned_apps;
    bool operator==(const DockConfig&) const = default;
};

struct AnimationConfig {
    bool enabled = false;
    bool shell = true;
    int duration = 150;
    std::string easing = "ease-out";
};

struct ScreenshotConfig {
    bool notification = false;
    bool sound = false;
    bool clipboard = true;
    bool save = false;
    std::string directory;
    std::string filename = "Screenshot-%Y-%m-%d_%H-%M-%S";
};

struct NotificationConfig {
    bool visible = true;
    bool do_not_disturb = false;
    int timeout = 5000;
    std::string position = "top-right";
    bool operator==(const NotificationConfig&) const = default;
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
    std::vector<WindowRule> window_rules;
    PanelConfig panel;
    DockConfig dock;
    StartupConfig startup;
    AnimationConfig animations;
    ScreenshotConfig screenshots;
    NotificationConfig notifications;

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
    static toml::table serialize(const Config& cfg);
    bool parse(const toml::table& table, Config& candidate);
    bool commit(const toml::table& table, Config candidate, std::string& error);

    // Validate configuration
    void validate(Config& cfg);

    // Register callback for config changes
    using ChangeCallback = std::function<void(const Config&)>;
    void on_change(ChangeCallback cb);

private:
    bool initialize_from(const std::filesystem::path& path);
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
