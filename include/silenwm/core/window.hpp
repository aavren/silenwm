#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include "silenwm/common/math.hpp"
#include <string>
#include <functional>
#include <optional>

struct wlr_xdg_toplevel;
struct wlr_xdg_surface;
struct wlr_surface;
struct wlr_scene_tree;
struct wlr_scene_rect;
struct wlr_box;

namespace silenwm {

class Compositor;
class Workspace;
class Output;

enum class WindowType {
    Toplevel,
    Dialog,
    Popup,
    Utility,
    Toolbar,
    Menu,
    Splash,
    Dropdown,
    Notification,
};

enum class WindowState {
    None = 0,
    Maximized = 1 << 0,
    Fullscreen = 1 << 1,
    Tiled = 1 << 2,
    Floating = 1 << 3,
    Minimized = 1 << 4,
    Activated = 1 << 5,
};

inline WindowState operator|(WindowState a, WindowState b) {
    return static_cast<WindowState>(static_cast<int>(a) | static_cast<int>(b));
}
inline WindowState operator&(WindowState a, WindowState b) {
    return static_cast<WindowState>(static_cast<int>(a) & static_cast<int>(b));
}
inline WindowState operator^(WindowState a, WindowState b) {
    return static_cast<WindowState>(static_cast<int>(a) ^ static_cast<int>(b));
}
inline WindowState operator~(WindowState a) {
    return static_cast<WindowState>(~static_cast<int>(a));
}
inline WindowState& operator|=(WindowState& a, WindowState b) { return a = a | b; }
inline WindowState& operator&=(WindowState& a, WindowState b) { return a = a & b; }
inline WindowState& operator^=(WindowState& a, WindowState b) { return a = a ^ b; }

class Window {
public:
    Window(Compositor* compositor, wlr_xdg_toplevel* toplevel);
    ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // Getters
    uint64_t id() const { return id_; }
    wlr_xdg_toplevel* toplevel() const { return toplevel_; }
    wlr_xdg_surface* xdg_surface() const { return xdg_surface_; }
    wlr_surface* surface() const { return surface_; }
    const std::string& title() const { return title_; }
    const std::string& app_id() const { return app_id_; }
    WindowType type() const { return type_; }
    WindowState state() const { return state_; }
    Workspace* workspace() const { return workspace_; }
    Output* output() const { return output_; }
    const Rect& geometry() const { return geometry_; }
    const Rect& pending_geometry() const { return pending_geometry_; }
    bool mapped() const { return mapped_; }
    bool fullscreen() const { return (state_ & WindowState::Fullscreen) != WindowState::None; }
    bool floating() const { return (state_ & WindowState::Floating) != WindowState::None; }
    bool tiled() const { return (state_ & WindowState::Tiled) != WindowState::None; }
    bool maximized() const { return (state_ & WindowState::Maximized) != WindowState::None; }
    bool activated() const { return (state_ & WindowState::Activated) != WindowState::None; }

    // Geometry
    void set_geometry(const Rect& geom);
    void set_pending_geometry(const Rect& geom) { pending_geometry_ = geom; }
    void apply_pending_geometry();

    // State management
    void set_state(WindowState state, bool enabled = true);
    void toggle_floating();
    void toggle_fullscreen();
    void toggle_maximized();
    void activate(bool active = true);
    void close();

    // Workspace/Output
    void move_to_workspace(Workspace* workspace);
    void move_to_output(Output* output);

    // Z-order
    void bring_to_front();
    void send_to_back();

    // Borders
    void update_border();
    void set_border_color(const Color& color);

    // Scene graph
    wlr_scene_tree* scene_tree() const { return scene_tree_; }
    wlr_scene_rect* border_top() const { return border_top_; }
    wlr_scene_rect* border_bottom() const { return border_bottom_; }
    wlr_scene_rect* border_left() const { return border_left_; }
    wlr_scene_rect* border_right() const { return border_right_; }

    // Events
    using GeometryCallback = std::function<void(const Rect& old_geom, const Rect& new_geom)>;
    void on_geometry_changed(GeometryCallback cb) { geometry_callbacks_.push_back(std::move(cb)); }

    using StateCallback = std::function<void(WindowState old_state, WindowState new_state)>;
    void on_state_changed(StateCallback cb) { state_callbacks_.push_back(std::move(cb)); }

    using CloseCallback = std::function<void()>;
    void on_close(CloseCallback cb) { close_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    uint64_t id_;
    wlr_xdg_toplevel* toplevel_ = nullptr;
    wlr_xdg_surface* xdg_surface_ = nullptr;
    wlr_surface* surface_ = nullptr;

    std::string title_;
    std::string app_id_;
    WindowType type_ = WindowType::Toplevel;
    WindowState state_ = WindowState::None;

    Workspace* workspace_ = nullptr;
    Output* output_ = nullptr;

    Rect geometry_{0, 0, 0, 0};
    Rect pending_geometry_{0, 0, 0, 0};
    Rect saved_geometry_{0, 0, 0, 0};  // For floating/fullscreen toggle

    bool mapped_ = false;

    // Scene graph
    wlr_scene_tree* scene_tree_ = nullptr;
    wlr_scene_tree* content_tree_ = nullptr;
    wlr_scene_rect* border_top_ = nullptr;
    wlr_scene_rect* border_bottom_ = nullptr;
    wlr_scene_rect* border_left_ = nullptr;
    wlr_scene_rect* border_right_ = nullptr;

    // Listeners
    Listener map_listener_;
    Listener unmap_listener_;
    Listener destroy_listener_;
    Listener request_maximize_listener_;
    Listener request_fullscreen_listener_;
    Listener request_minimize_listener_;
    Listener request_move_listener_;
    Listener request_resize_listener_;
    Listener set_title_listener_;
    Listener set_app_id_listener_;
    Listener new_popup_listener_;
    Listener acknowledge_configure_listener_;

    std::vector<GeometryCallback> geometry_callbacks_;
    std::vector<StateCallback> state_callbacks_;
    std::vector<CloseCallback> close_callbacks_;

    // Static callbacks
    static void on_map(wl_listener* listener, void* data);
    static void on_unmap(wl_listener* listener, void* data);
    static void on_destroy(wl_listener* listener, void* data);
    static void on_request_maximize(wl_listener* listener, void* data);
    static void on_request_fullscreen(wl_listener* listener, void* data);
    static void on_request_minimize(wl_listener* listener, void* data);
    static void on_request_move(wl_listener* listener, void* data);
    static void on_request_resize(wl_listener* listener, void* data);
    static void on_set_title(wl_listener* listener, void* data);
    static void on_set_app_id(wl_listener* listener, void* data);
    static void on_new_popup(wl_listener* listener, void* data);
    static void on_acknowledge_configure(wl_listener* listener, void* data);
};

}  // namespace silenwm