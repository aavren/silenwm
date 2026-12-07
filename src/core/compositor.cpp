#include "silenwm/core/compositor.hpp"
#include "silenwm/core/ipc.hpp"
#include "silenwm/core/tiling.hpp"
#include "silenwm/common/logging.hpp"

#include <json/json.h>

#include <wayland-server-core.h>
extern "C" {
#include <wlr/backend.h>
#include <wlr/backend/libinput.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_data_control_v1.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
#include <wlr/types/wlr_idle_inhibit_v1.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_output_management_v1.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_primary_selection_v1.h>
#include <wlr/types/wlr_primary_selection.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_activation_v1.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/box.h>
#include <wlr/util/edges.h>
#include <wlr/util/log.h>
#include <wlr/xwayland/xwayland.h>

}
#include <libinput.h>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cmath>
#include <csignal>
#include <cstring>
#include <ctime>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace silenwm {

struct CompositorImpl;

namespace {

constexpr int kMinWindowSize = 80;

struct Output;
struct View;
struct Keyboard;
struct LayerSurface;

struct Workspace {
    int index = 0;
    std::vector<View*> views;
    View* focused = nullptr;
};

struct Output {
    CompositorImpl* impl = nullptr;
    struct wlr_output* wlr_output = nullptr;
    wlr_scene_output* scene_output = nullptr;
    wlr_output_layout_output* layout_output = nullptr;
    wlr_scene_rect* background = nullptr;
    wlr_box usable{};
    int active_workspace = 0;
    std::string name;
    std::vector<std::unique_ptr<Workspace>> workspaces;
    wl_listener frame{};
    wl_listener request_state{};
    wl_listener destroy{};
};

enum class ViewKind { Xdg, X11 };
enum class CursorMode { Passthrough, Move, Resize };

struct View {
    CompositorImpl* impl = nullptr;
    int id = 0;
    ViewKind kind = ViewKind::Xdg;
    wlr_xdg_toplevel* xdg = nullptr;
    wlr_xwayland_surface* x11 = nullptr;
    wlr_scene_tree* group = nullptr;
    wlr_scene_tree* surface_tree = nullptr;
    wlr_scene_rect* border = nullptr;
    bool mapped = false;
    bool floating = false;
    bool fullscreen = false;
    bool dialog = false;
    bool override_redirect = false;
    int workspace = 0;
    Output* output = nullptr;
    wlr_box target{};
    wlr_box float_geometry{};
    int tiled_border = 0;
    bool animating = false;
    int64_t anim_start_ms = 0;
    int anim_from_x = 0;
    int anim_from_y = 0;
    std::string title;
    std::string app_id;
    pid_t pid = 0;
    wlr_foreign_toplevel_handle_v1* foreign = nullptr;
    wl_listener map{};
    wl_listener unmap{};
    wl_listener commit{};
    wl_listener destroy{};
    wl_listener request_move{};
    wl_listener request_resize{};
    wl_listener request_fullscreen{};
    wl_listener request_maximize{};
    wl_listener set_title{};
    wl_listener set_app_id{};
    wl_listener associate{};
    wl_listener dissociate{};
    wl_listener x_map{};
    wl_listener x_unmap{};
    wl_listener request_configure{};
    wl_listener request_activate{};
    wl_listener foreign_activate{};
    wl_listener foreign_close{};
};

struct Keyboard {
    CompositorImpl* impl = nullptr;
    struct wlr_keyboard* wlr_keyboard = nullptr;
    struct xkb_context* xkb_context = nullptr;
    std::array<bool, KEY_CNT> consumed_keys{};
    wl_listener modifiers{};
    wl_listener key{};
    wl_listener destroy{};
};

struct LayerSurface {
    CompositorImpl* impl = nullptr;
    wlr_layer_surface_v1* surface = nullptr;
    wlr_scene_layer_surface_v1* scene = nullptr;
    Output* output = nullptr;
    wl_listener commit{};
    wl_listener destroy{};
    wl_listener new_popup{};
};

struct Popup {
    CompositorImpl* impl = nullptr;
    wlr_xdg_popup* popup = nullptr;
    wl_listener commit{};
    wl_listener destroy{};
};

enum class Action {
    None,
    Spawn,
    Terminal,
    Launcher,
    CloseWindow,
    ToggleFloating,
    ToggleFullscreen,
    FocusLeft,
    FocusDown,
    FocusUp,
    FocusRight,
    MoveLeft,
    MoveDown,
    MoveUp,
    MoveRight,
    SwitchWorkspace,
    MoveToWorkspace,
    Settings,
    ReloadConfig,
    LockScreen,
    Quit,
};

struct Binding {
    uint32_t mods = 0;
    xkb_keysym_t sym = XKB_KEY_NoSymbol;
    Action action = Action::None;
    int arg = 0;
    std::string command;
};

}  // namespace

static int64_t now_ms() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

static void color_array(const Color& color, float out[4]) {
    out[0] = color.r;
    out[1] = color.g;
    out[2] = color.b;
    out[3] = color.a;
}

static uint32_t parse_modifier(const std::string& token) {
    if (token == "super" || token == "logo" || token == "meta" || token == "win") {
        return WLR_MODIFIER_LOGO;
    }
    if (token == "shift") {
        return WLR_MODIFIER_SHIFT;
    }
    if (token == "ctrl" || token == "control") {
        return WLR_MODIFIER_CTRL;
    }
    if (token == "alt" || token == "mod1") {
        return WLR_MODIFIER_ALT;
    }
    return 0;
}

static std::string lower_copy(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

static xkb_keysym_t parse_keysym(const std::string& token) {
    const std::string key = lower_copy(token);
    if (key == "return" || key == "enter") return XKB_KEY_Return;
    if (key == "space") return XKB_KEY_space;
    if (key == "escape" || key == "esc") return XKB_KEY_Escape;
    if (key == "tab") return XKB_KEY_Tab;
    if (key == "backspace") return XKB_KEY_BackSpace;
    if (key == "delete" || key == "del") return XKB_KEY_Delete;
    if (key == "home") return XKB_KEY_Home;
    if (key == "end") return XKB_KEY_End;
    if (key == "pageup") return XKB_KEY_Page_Up;
    if (key == "pagedown") return XKB_KEY_Page_Down;
    if (key == "left") return XKB_KEY_Left;
    if (key == "right") return XKB_KEY_Right;
    if (key == "up") return XKB_KEY_Up;
    if (key == "down") return XKB_KEY_Down;
    return xkb_keysym_from_name(token.c_str(), XKB_KEYSYM_CASE_INSENSITIVE);
}


struct CompositorImpl {
    CompositorImpl(ConfigManager& manager, Compositor& owner_ref)
        : config_manager(manager), owner(&owner_ref) {}
    ~CompositorImpl() { destroy(); }

    ConfigManager& config_manager;
    Compositor* owner = nullptr;
    const Config& config() const { return config_manager.get(); }

    wl_display* display = nullptr;
    wlr_backend* backend = nullptr;
    wlr_renderer* renderer = nullptr;
    wlr_allocator* allocator = nullptr;
    wlr_compositor* compositor = nullptr;
    wlr_output_layout* output_layout = nullptr;
    wlr_scene* scene = nullptr;
    wlr_scene_output_layout* scene_layout = nullptr;
    wlr_scene_tree* background_tree = nullptr;
    wlr_scene_tree* bottom_tree = nullptr;
    wlr_scene_tree* window_tree = nullptr;
    wlr_scene_tree* top_tree = nullptr;
    wlr_scene_tree* overlay_tree = nullptr;
    wlr_scene_tree* fullscreen_tree = nullptr;

    wlr_xdg_shell* xdg_shell = nullptr;
    wlr_xdg_decoration_manager_v1* xdg_decoration_manager = nullptr;
    wlr_layer_shell_v1* layer_shell = nullptr;
    wlr_seat* seat = nullptr;
    wlr_cursor* cursor = nullptr;
    wlr_xcursor_manager* cursor_mgr = nullptr;
    wlr_xwayland* xwayland = nullptr;
    wlr_screencopy_manager_v1* screencopy_manager = nullptr;
    wlr_foreign_toplevel_manager_v1* foreign_manager = nullptr;
    wlr_output_manager_v1* output_manager = nullptr;
    wlr_xdg_output_manager_v1* xdg_output_manager = nullptr;
    wlr_idle_notifier_v1* idle_notifier = nullptr;
    wlr_idle_inhibit_manager_v1* idle_inhibit = nullptr;
    wlr_fractional_scale_manager_v1* fractional_scale_manager = nullptr;
    wlr_session_lock_manager_v1* session_lock_manager = nullptr;
    wlr_xdg_activation_v1* xdg_activation = nullptr;
    std::unique_ptr<IpcServer> ipc;
    std::string socket_name;

    std::vector<std::unique_ptr<Output>> outputs;
    std::vector<std::unique_ptr<View>> views;
    std::vector<std::unique_ptr<Keyboard>> keyboards;
    std::vector<std::unique_ptr<LayerSurface>> layer_surfaces;
    std::vector<std::unique_ptr<Popup>> popups;
    std::vector<Binding> bindings;

    View* focused_view = nullptr;
    LayerSurface* focused_layer = nullptr;
    Output* focused_output = nullptr;
    int next_view_id = 1;

    wl_listener backend_new_output{};
    wl_listener backend_new_input{};
    wl_listener new_xdg_toplevel{};
    wl_listener new_xdg_popup{};
    wl_listener new_layer_surface{};
    wl_listener decoration_new_toplevel{};
    wl_listener seat_request_cursor{};
    wl_listener seat_request_selection{};
    wl_listener seat_request_primary_selection{};
    wl_listener cursor_motion{};
    wl_listener cursor_motion_absolute{};
    wl_listener cursor_button{};
    wl_listener cursor_axis{};
    wl_listener cursor_frame{};
    wl_listener xwayland_new_surface{};

    CursorMode cursor_mode = CursorMode::Passthrough;
    View* grabbed_view = nullptr;
    double grab_x = 0;
    double grab_y = 0;
    wlr_box grab_geobox{};
    uint32_t resize_edges = 0;
    uint32_t compositor_grab_button = 0;

    wl_event_source* animation_timer = nullptr;
    wl_event_source* child_timer = nullptr;
    wl_event_source* interrupt_source = nullptr;
    wl_event_source* terminate_source = nullptr;
    sigset_t original_signal_mask{};
    std::vector<pid_t> children;

    bool init();
    int run();
    void destroy();
    void terminate();
    bool reload_config();
    void notify_state();
    std::string state_json() const;

    Output* output_from_wlr(wlr_output* wlr_output);
    View* view_from_surface(wlr_surface* surface);
    LayerSurface* layer_from_surface(wlr_surface* surface);
    wlr_surface* surface_at(double lx, double ly, double* sx, double* sy,
                            View** out_view, LayerSurface** out_layer);
    Output* focused_or_first_output();
    Workspace* workspace_for(View* view);
    Workspace* active_workspace(Output* output);

    void arrange_output(Output* output);
    void arrange_all();
    void retile(Output* output);
    void apply_geometry(View* view, const wlr_box& box, bool animate);
    void update_border(View* view);
    void update_borders();
    void update_visibility(Output* output);
    void focus_view(View* view, bool raise = true);
    void focus_workspace(Output* output, int index);
    void focus_next(Output* output, int direction);
    View* directional_neighbor(Output* output, Direction direction, bool tiled_only);
    void move_focused(Output* output, Direction direction);
    void move_view_to_workspace(View* view, int index);
    void toggle_floating(View* view);
    void toggle_fullscreen(View* view);
    void close_view(View* view);
    void begin_interactive(View* view, CursorMode mode, uint32_t edges);
    void reset_cursor_mode();

    void add_view_to_workspace(View* view, Output* output, int workspace);
    void remove_view_from_workspace(View* view);
    void set_view_output(View* view, Output* output);
    void update_foreign_toplevel(View* view);
    void destroy_foreign_toplevel(View* view);

    void rebuild_bindings();
    const Binding* find_keybinding(uint32_t mods, xkb_keysym_t sym) const;
    void execute_action(const Binding& binding);
    void apply_keyboard_config(Keyboard* keyboard);
    void process_key(Keyboard& keyboard, const wlr_keyboard_key_event& event);
    void enter_keyboard(wlr_surface* surface);
    void process_cursor_motion(uint32_t time_msec);
    void process_cursor_button(uint32_t time_msec, uint32_t button, uint32_t state);
    bool spawn_command(const std::string& command);

    void add_output(wlr_output* wlr_output);
    void add_input(wlr_input_device* device);
    void add_popup(wlr_xdg_popup* popup, wlr_scene_tree* parent);
    void setup_x11_view(View* view);
    void unmap_view(View* view);

    static void handle_new_output(wl_listener* listener, void* data);
    static void handle_output_destroy(wl_listener* listener, void* data);
    static void handle_output_frame(wl_listener* listener, void* data);
    static void handle_output_request_state(wl_listener* listener, void* data);
    static void handle_new_input(wl_listener* listener, void* data);
    static void handle_keyboard_modifiers(wl_listener* listener, void* data);
    static void handle_keyboard_key(wl_listener* listener, void* data);
    static void handle_keyboard_destroy(wl_listener* listener, void* data);
    static void handle_cursor_motion(wl_listener* listener, void* data);
    static void handle_cursor_motion_absolute(wl_listener* listener, void* data);
    static void handle_cursor_button(wl_listener* listener, void* data);
    static void handle_cursor_axis(wl_listener* listener, void* data);
    static void handle_cursor_frame(wl_listener* listener, void* data);
    static void handle_seat_request_cursor(wl_listener* listener, void* data);
    static void handle_seat_request_selection(wl_listener* listener, void* data);
    static void handle_seat_request_primary_selection(wl_listener* listener, void* data);
    static void handle_new_xdg_toplevel(wl_listener* listener, void* data);
    static void handle_new_xdg_popup(wl_listener* listener, void* data);
    static void handle_new_decoration(wl_listener* listener, void* data);
    static void handle_new_layer_surface(wl_listener* listener, void* data);
    static void handle_new_layer_popup(wl_listener* listener, void* data);
    static void handle_layer_commit(wl_listener* listener, void* data);
    static void handle_layer_destroy(wl_listener* listener, void* data);
    static void handle_xdg_map(wl_listener* listener, void* data);
    static void handle_xdg_unmap(wl_listener* listener, void* data);
    static void handle_xdg_commit(wl_listener* listener, void* data);
    static void handle_xdg_destroy(wl_listener* listener, void* data);
    static void handle_xdg_request_move(wl_listener* listener, void* data);
    static void handle_xdg_request_resize(wl_listener* listener, void* data);
    static void handle_xdg_request_fullscreen(wl_listener* listener, void* data);
    static void handle_xdg_request_maximize(wl_listener* listener, void* data);
    static void handle_xdg_set_title(wl_listener* listener, void* data);
    static void handle_xdg_set_app_id(wl_listener* listener, void* data);
    static void handle_xdg_associate(wl_listener* listener, void* data);
    static void handle_xdg_dissociate(wl_listener* listener, void* data);
    static void handle_x11_associate(wl_listener* listener, void* data);
    static void handle_x11_dissociate(wl_listener* listener, void* data);
    static void handle_x11_map(wl_listener* listener, void* data);
    static void handle_x11_unmap(wl_listener* listener, void* data);
    static void handle_x11_destroy(wl_listener* listener, void* data);
    static void handle_x11_request_configure(wl_listener* listener, void* data);
    static void handle_x11_request_activate(wl_listener* listener, void* data);
    static void handle_xwayland_surface(wl_listener* listener, void* data);
    static void handle_popup_commit(wl_listener* listener, void* data);
    static void handle_popup_destroy(wl_listener* listener, void* data);
    static int handle_animation_timer(void* data);
    static int reap_children(void* data);
};

static bool parse_binding(const std::string& spec, Binding* out) {
    if (!out || spec.empty()) {
        return false;
    }
    out->mods = 0;
    out->sym = XKB_KEY_NoSymbol;
    size_t start = 0;
    while (start <= spec.size()) {
        size_t plus = spec.find('+', start);
        std::string token = spec.substr(start, plus == std::string::npos
                                                   ? std::string::npos
                                                   : plus - start);
        if (token.empty()) {
            return false;
        }
        uint32_t mod = parse_modifier(lower_copy(token));
        if (mod != 0) {
            out->mods |= mod;
        } else {
            out->sym = xkb_keysym_to_lower(parse_keysym(token));
            if (out->sym == XKB_KEY_NoSymbol) {
                return false;
            }
        }
        if (plus == std::string::npos) {
            break;
        }
        start = plus + 1;
    }
    return out->sym != XKB_KEY_NoSymbol;
}


// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

Output* CompositorImpl::output_from_wlr(wlr_output* wlr_output) {
    for (auto& output : outputs) {
        if (output->wlr_output == wlr_output) {
            return output.get();
        }
    }
    return nullptr;
}

Output* CompositorImpl::focused_or_first_output() {
    if (focused_output && !outputs.empty()) {
        return focused_output;
    }
    if (!outputs.empty()) {
        return outputs.front().get();
    }
    return nullptr;
}

Workspace* CompositorImpl::active_workspace(Output* output) {
    if (!output || output->workspaces.empty()) {
        return nullptr;
    }
    return output->workspaces[static_cast<size_t>(output->active_workspace)].get();
}

Workspace* CompositorImpl::workspace_for(View* view) {
    if (!view || !view->output || view->output->workspaces.empty()) {
        return nullptr;
    }
    if (view->workspace < 0 ||
        view->workspace >= static_cast<int>(view->output->workspaces.size())) {
        return nullptr;
    }
    return view->output->workspaces[static_cast<size_t>(view->workspace)].get();
}

View* CompositorImpl::view_from_surface(wlr_surface* surface) {
    for (auto& view : views) {
        if (view->kind == ViewKind::Xdg && view->xdg &&
            view->xdg->base->surface == surface) {
            return view.get();
        }
        if (view->kind == ViewKind::X11 && view->x11 && view->x11->surface == surface) {
            return view.get();
        }
    }
    return nullptr;
}

LayerSurface* CompositorImpl::layer_from_surface(wlr_surface* surface) {
    for (auto& layer : layer_surfaces) {
        if (layer->surface && layer->surface->surface == surface) {
            return layer.get();
        }
    }
    return nullptr;
}

wlr_surface* CompositorImpl::surface_at(double lx, double ly, double* sx, double* sy,
                              View** out_view, LayerSurface** out_layer) {
    if (out_view) {
        *out_view = nullptr;
    }
    if (out_layer) {
        *out_layer = nullptr;
    }
    wlr_scene_node* node = wlr_scene_node_at(&scene->tree.node, lx, ly, sx, sy);
    if (!node || node->type != WLR_SCENE_NODE_BUFFER) {
        return nullptr;
    }
    wlr_scene_buffer* buffer = wlr_scene_buffer_from_node(node);
    wlr_scene_surface* scene_surface = wlr_scene_surface_try_from_buffer(buffer);
    if (!scene_surface) {
        return nullptr;
    }
    wlr_surface* surface = scene_surface->surface;

    wlr_scene_tree* tree = node->parent;
    while (tree && !tree->node.data) {
        tree = tree->node.parent;
    }
    if (tree && tree->node.data) {
        // Determine whether this tree belongs to a View or a LayerSurface.
        for (auto& view : views) {
            if (view->group == tree) {
                if (out_view) {
                    *out_view = view.get();
                }
                return surface;
            }
        }
        for (auto& layer : layer_surfaces) {
            if (layer->scene && layer->scene->tree == tree) {
                if (out_layer) {
                    *out_layer = layer.get();
                }
                return surface;
            }
        }
    }
    return surface;
}

void CompositorImpl::update_border(View* view) {
    if (!view || !view->border) {
        return;
    }
    int width = static_cast<int>(config().appearance.border_width);
    if (!view->floating) {
        width = view->tiled_border;
    }
    if (!view->mapped || width <= 0 || view->fullscreen || view->override_redirect) {
        wlr_scene_node_set_enabled(&view->border->node, false);
        return;
    }
    wlr_scene_node_set_enabled(&view->border->node, true);
    wlr_scene_rect_set_size(view->border, view->target.width + width * 2,
                            view->target.height + width * 2);
    wlr_scene_node_set_position(&view->border->node, -width, -width);
    float color[4];
    color_array(view == focused_view ? config().appearance.focused_border
                                     : config().appearance.unfocused_border,
                color);
    wlr_scene_rect_set_color(view->border, color);
}

void CompositorImpl::update_borders() {
    for (auto& view : views) {
        update_border(view.get());
    }
}

void CompositorImpl::apply_geometry(View* view, const wlr_box& box, bool animate) {
    if (!view || !view->group) {
        return;
    }
    wlr_box target = box;
    target.width = std::max(target.width, 1);
    target.height = std::max(target.height, 1);
    view->target = target;

    if (view->kind == ViewKind::Xdg && view->xdg) {
        constexpr uint32_t all_edges = WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT;
        wlr_xdg_toplevel_set_tiled(view->xdg, view->floating || view->fullscreen ? 0 : all_edges);
        wlr_xdg_toplevel_set_size(view->xdg, static_cast<uint32_t>(target.width),
                                  static_cast<uint32_t>(target.height));
    } else if (view->kind == ViewKind::X11 && view->x11) {
        wlr_xwayland_surface_configure(view->x11, static_cast<int16_t>(target.x),
                                       static_cast<int16_t>(target.y),
                                       static_cast<uint16_t>(target.width),
                                       static_cast<uint16_t>(target.height));
    }
    update_border(view);

    bool should_animate = animate && config().animations.enabled &&
                          config().window_management.animate && view->mapped &&
                          !view->fullscreen;
    if (should_animate) {
        view->animating = true;
        view->anim_start_ms = now_ms();
        view->anim_from_x = view->group->node.x;
        view->anim_from_y = view->group->node.y;
        if (animation_timer) {
            wl_event_source_timer_update(animation_timer, 16);
        }
    } else {
        view->animating = false;
        wlr_scene_node_set_position(&view->group->node, target.x, target.y);
    }
}

void CompositorImpl::arrange_output(Output* output) {
    if (!output || !output->wlr_output) {
        return;
    }
    wlr_box full{};
    wlr_output_layout_get_box(output_layout, output->wlr_output, &full);
    wlr_box usable = full;

    static const std::array<enum zwlr_layer_shell_v1_layer, 4> layers = {
        ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND,
        ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM,
        ZWLR_LAYER_SHELL_V1_LAYER_TOP,
        ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY,
    };
    for (auto layer_kind : layers) {
        for (auto& layer : layer_surfaces) {
            if (!layer->surface || !layer->scene || layer->output != output) {
                continue;
            }
            if (layer->surface->pending.layer != layer_kind &&
                layer->surface->current.layer != layer_kind) {
                continue;
            }
            wlr_scene_layer_surface_v1_configure(layer->scene, &full, &usable);
        }
    }

    output->usable = usable;
    if (output->background) {
        float color[4];
        color_array(config().appearance.background, color);
        wlr_scene_rect_set_color(output->background, color);
        wlr_scene_rect_set_size(output->background, full.width, full.height);
        wlr_scene_node_set_position(&output->background->node, full.x, full.y);
    }
    retile(output);
}

void CompositorImpl::arrange_all() {
    for (auto& output : outputs) {
        arrange_output(output.get());
    }
}

void CompositorImpl::retile(Output* output) {
    if (!output) {
        return;
    }
    Workspace* workspace = active_workspace(output);
    if (!workspace) {
        return;
    }
    std::vector<View*> tiled;
    for (View* view : workspace->views) {
        if (view->mapped && !view->floating && !view->fullscreen) {
            tiled.push_back(view);
        }
    }
    const auto [x, y, width, height] = output->usable;
    const auto& layout = config().layout;
    const int count = static_cast<int>(tiled.size());
    for (int i = 0; i < count; ++i) {
        const auto slot = tile_box({x, y, width, height}, i, count, layout.mode,
                                   layout.master_ratio, layout.outer_gap, layout.inner_gap);
        const int border = fitted_border(slot, config().appearance.border_width);
        View* view = tiled[static_cast<size_t>(i)];
        view->tiled_border = border;
        apply_geometry(view, {slot.x + border, slot.y + border,
                             slot.width - border * 2, slot.height - border * 2},
                       layout.mode != "monocle");
    }
    if (layout.mode == "monocle" && workspace->focused && !workspace->focused->floating &&
        !workspace->focused->fullscreen) {
        wlr_scene_node_raise_to_top(&workspace->focused->group->node);
    }

    for (View* view : workspace->views) {
        if (view->fullscreen && view->mapped) {
            wlr_box full{};
            wlr_output_layout_get_box(output_layout, output->wlr_output, &full);
            apply_geometry(view, full, false);
        }
    }
    update_borders();
}

void CompositorImpl::update_visibility(Output* output) {
    if (!output) {
        return;
    }
    for (auto& view : views) {
        if (view->output != output) {
            continue;
        }
        bool visible = view->mapped && view->workspace == output->active_workspace;
        if (view->group) {
            wlr_scene_node_set_enabled(&view->group->node, visible);
        }
    }
}

void CompositorImpl::add_view_to_workspace(View* view, Output* output, int workspace_index) {
    if (!view || !output) {
        return;
    }
    if (workspace_index < 0 ||
        workspace_index >= static_cast<int>(output->workspaces.size())) {
        workspace_index = 0;
    }
    view->output = output;
    view->workspace = workspace_index;
    Workspace* workspace = output->workspaces[static_cast<size_t>(workspace_index)].get();
    if (std::find(workspace->views.begin(), workspace->views.end(), view) ==
        workspace->views.end()) {
        workspace->views.push_back(view);
    }
    view->group->node.data = view;
    if (output->active_workspace == workspace_index) {
        wlr_scene_node_set_enabled(&view->group->node, view->mapped);
    } else {
        wlr_scene_node_set_enabled(&view->group->node, false);
    }
}

void CompositorImpl::remove_view_from_workspace(View* view) {
    Workspace* workspace = workspace_for(view);
    if (workspace) {
        workspace->views.erase(
            std::remove(workspace->views.begin(), workspace->views.end(), view),
            workspace->views.end());
        if (workspace->focused == view) {
            workspace->focused = workspace->views.empty() ? nullptr : workspace->views.back();
        }
    }
    if (focused_view == view) {
        focused_view = nullptr;
    }
    if (grabbed_view == view) {
        reset_cursor_mode();
    }
}

void CompositorImpl::set_view_output(View* view, Output* output) {
    if (!view || !output || view->output == output) {
        return;
    }
    remove_view_from_workspace(view);
    add_view_to_workspace(view, output, output->active_workspace);
    update_foreign_toplevel(view);
}

void CompositorImpl::focus_view(View* view, bool raise) {
    if (!view || !view->mapped) {
        return;
    }
    if (view->output && view->workspace != view->output->active_workspace) {
        focus_workspace(view->output, view->workspace);
    }
    View* previous = focused_view;
    if (previous && previous != view) {
        if (previous->kind == ViewKind::Xdg && previous->xdg) {
            wlr_xdg_toplevel_set_activated(previous->xdg, false);
        }
        if (previous->foreign) {
            wlr_foreign_toplevel_handle_v1_set_activated(previous->foreign, false);
        }
    }
    focused_view = view;
    if (view->output) {
        focused_output = view->output;
        Workspace* workspace = workspace_for(view);
        if (workspace) {
            workspace->focused = view;
        }
    }
    if (view->kind == ViewKind::Xdg && view->xdg) {
        wlr_xdg_toplevel_set_activated(view->xdg, true);
    }
    if (view->foreign) {
        wlr_foreign_toplevel_handle_v1_set_activated(view->foreign, true);
    }
    if (raise) {
        wlr_scene_node_raise_to_top(&view->group->node);
    }
    focused_layer = nullptr;

    if (view->xdg) {
        enter_keyboard(view->xdg->base->surface);
    } else if (view->x11) {
        enter_keyboard(view->x11->surface);
    }
    if (idle_notifier) {
        wlr_idle_notifier_v1_notify_activity(idle_notifier, seat);
    }
    update_borders();
    notify_state();
}

void CompositorImpl::focus_workspace(Output* output, int index) {
    if (!output || index < 0 ||
        index >= static_cast<int>(output->workspaces.size())) {
        return;
    }
    if (output->active_workspace == index && focused_output == output) {
        return;
    }
    output->active_workspace = index;
    focused_output = output;
    update_visibility(output);
    retile(output);
    Workspace* workspace = active_workspace(output);
    View* target = workspace ? workspace->focused : nullptr;
    if (!target || !target->mapped) {
        target = nullptr;
        if (workspace) {
            for (View* view : workspace->views) {
                if (view->mapped) {
                    target = view;
                    break;
                }
            }
        }
    }
    if (target) {
        focus_view(target, true);
    } else {
        if (focused_view && focused_view->xdg) {
            wlr_xdg_toplevel_set_activated(focused_view->xdg, false);
        }
        if (focused_view && focused_view->foreign) {
            wlr_foreign_toplevel_handle_v1_set_activated(focused_view->foreign, false);
        }
        focused_view = nullptr;
        focused_layer = nullptr;
        if (seat) {
            wlr_seat_keyboard_clear_focus(seat);
        }
    }
    update_borders();
    notify_state();
}

void CompositorImpl::focus_next(Output* output, int direction) {
    Workspace* workspace = active_workspace(output);
    if (!workspace || workspace->views.empty()) {
        return;
    }
    std::vector<View*> candidates;
    for (View* view : workspace->views) {
        if (view->mapped && !view->override_redirect) {
            candidates.push_back(view);
        }
    }
    if (candidates.empty()) {
        return;
    }
    auto it = std::find(candidates.begin(), candidates.end(), focused_view);
    const int count = static_cast<int>(candidates.size());
    const int index = it == candidates.end()
        ? (direction < 0 ? count - 1 : 0)
        : (static_cast<int>(it - candidates.begin()) + direction + count) % count;
    focus_view(candidates[static_cast<size_t>(index)], true);
}

View* CompositorImpl::directional_neighbor(Output* output, Direction direction, bool tiled_only) {
    Workspace* workspace = active_workspace(output);
    if (!workspace || !focused_view || workspace_for(focused_view) != workspace ||
        (tiled_only && (focused_view->floating || focused_view->fullscreen))) {
        return nullptr;
    }
    const auto box = [](const View* view) {
        const auto [x, y, width, height] = view->target;
        return TileBox{x, y, width, height};
    };
    const auto origin = box(focused_view);
    View* neighbor = nullptr;
    std::optional<NeighborScore> best;
    for (View* candidate : workspace->views) {
        if (candidate == focused_view || !candidate->mapped || candidate->override_redirect ||
            (tiled_only && (candidate->floating || candidate->fullscreen))) {
            continue;
        }
        const auto score = neighbor_score(origin, box(candidate), direction);
        if (score && (!best || *score < *best)) {
            neighbor = candidate;
            best = score;
        }
    }
    return neighbor;
}

void CompositorImpl::move_focused(Output* output, Direction direction) {
    View* neighbor = directional_neighbor(output, direction, true);
    if (!neighbor) {
        return;
    }
    auto& order = active_workspace(output)->views;
    std::iter_swap(std::find(order.begin(), order.end(), focused_view),
                   std::find(order.begin(), order.end(), neighbor));
    retile(output);
    notify_state();
}

void CompositorImpl::move_view_to_workspace(View* view, int index) {
    if (!view || !view->output) {
        return;
    }
    Output* output = view->output;
    if (index < 0 || index >= static_cast<int>(output->workspaces.size())) {
        return;
    }
    if (view->workspace == index) {
        return;
    }
    const bool was_focused = focused_view == view;
    if (was_focused) {
        if (view->xdg) {
            wlr_xdg_toplevel_set_activated(view->xdg, false);
        }
        if (view->foreign) {
            wlr_foreign_toplevel_handle_v1_set_activated(view->foreign, false);
        }
        wlr_seat_keyboard_clear_focus(seat);
    }
    remove_view_from_workspace(view);
    add_view_to_workspace(view, output, index);
    if (was_focused) {
        focus_next(output, 1);
    }
    retile(output);
    notify_state();
}

void CompositorImpl::toggle_floating(View* view) {
    if (!view || !view->mapped || view->fullscreen || !view->output) {
        return;
    }
    if (!view->floating) {
        view->floating = true;
        if (view->xdg) {
            wlr_xdg_toplevel_set_tiled(view->xdg, 0);
        }
        if (config().window_management.center_floating && view->output) {
            const wlr_box area = view->output->usable;
            int width = std::max(static_cast<int>(static_cast<float>(area.width) * 0.6f),
                                 kMinWindowSize);
            int height = std::max(static_cast<int>(static_cast<float>(area.height) * 0.6f),
                                  kMinWindowSize);
            wlr_box box{area.x + (area.width - width) / 2,
                        area.y + (area.height - height) / 2, width, height};
            apply_geometry(view, box, true);
        }
        wlr_scene_node_raise_to_top(&view->group->node);
    } else {
        view->floating = false;
    }
    retile(view->output);
    focus_view(view, true);
    notify_state();
}

void CompositorImpl::toggle_fullscreen(View* view) {
    if (!view || !view->mapped || !view->output) {
        return;
    }
    if (!view->fullscreen) {
        if (view->floating) {
            view->float_geometry = view->target;
        }
        view->fullscreen = true;
        wlr_scene_node_reparent(&view->group->node, fullscreen_tree);
        wlr_scene_node_raise_to_top(&view->group->node);
        wlr_box full{};
        wlr_output_layout_get_box(output_layout, view->output->wlr_output, &full);
        apply_geometry(view, full, false);
        if (view->border) {
            wlr_scene_node_set_enabled(&view->border->node, false);
        }
        if (view->kind == ViewKind::Xdg && view->xdg) {
            wlr_xdg_toplevel_set_fullscreen(view->xdg, true);
        } else if (view->kind == ViewKind::X11 && view->x11) {
            wlr_xwayland_surface_set_fullscreen(view->x11, true);
        }
        if (view->foreign) {
            wlr_foreign_toplevel_handle_v1_set_fullscreen(view->foreign, true);
        }
    } else {
        view->fullscreen = false;
        wlr_scene_node_reparent(&view->group->node, window_tree);
        if (view->kind == ViewKind::Xdg && view->xdg) {
            wlr_xdg_toplevel_set_fullscreen(view->xdg, false);
        } else if (view->kind == ViewKind::X11 && view->x11) {
            wlr_xwayland_surface_set_fullscreen(view->x11, false);
        }
        if (view->foreign) {
            wlr_foreign_toplevel_handle_v1_set_fullscreen(view->foreign, false);
        }
        if (view->floating && view->float_geometry.width > 0) {
            apply_geometry(view, view->float_geometry, false);
        }
        retile(view->output);
        focus_view(view, true);
    }
    notify_state();
}

void CompositorImpl::close_view(View* view) {
    if (!view) {
        return;
    }
    if (view->kind == ViewKind::Xdg && view->xdg) {
        wlr_xdg_toplevel_send_close(view->xdg);
    } else if (view->kind == ViewKind::X11 && view->x11) {
        wlr_xwayland_surface_close(view->x11);
    }
}

void CompositorImpl::reset_cursor_mode() {
    cursor_mode = CursorMode::Passthrough;
    grabbed_view = nullptr;
}

void CompositorImpl::begin_interactive(View* view, CursorMode mode, uint32_t edges) {
    if (!view || !view->mapped || !view->floating || view->fullscreen || !cursor) {
        return;
    }
    grabbed_view = view;
    cursor_mode = mode;
    if (mode == CursorMode::Move) {
        grab_x = cursor->x - view->group->node.x;
        grab_y = cursor->y - view->group->node.y;
    } else {
        grab_x = cursor->x;
        grab_y = cursor->y;
        grab_geobox = view->target;
        resize_edges = edges;
    }
}

void CompositorImpl::update_foreign_toplevel(View* view) {
    if (!view || !view->mapped || view->override_redirect) {
        return;
    }
    if (!view->foreign && foreign_manager) {
        view->foreign = wlr_foreign_toplevel_handle_v1_create(foreign_manager);
        if (!view->foreign) {
            return;
        }
        view->foreign->data = view;
        wlr_foreign_toplevel_handle_v1_set_title(view->foreign, view->title.c_str());
        wlr_foreign_toplevel_handle_v1_set_app_id(view->foreign, view->app_id.c_str());
        view->foreign_activate.notify = [](wl_listener* listener, void* data) {
            View* view = wl_container_of(listener, view, foreign_activate);
            (void)data;
            if (view && view->impl) {
                view->impl->focus_view(view, true);
            }
        };
        wl_signal_add(&view->foreign->events.request_activate, &view->foreign_activate);
        view->foreign_close.notify = [](wl_listener* listener, void* data) {
            View* view = wl_container_of(listener, view, foreign_close);
            (void)data;
            if (view && view->impl) {
                view->impl->close_view(view);
            }
        };
        wl_signal_add(&view->foreign->events.request_close, &view->foreign_close);
    }
    if (view->foreign) {
        wlr_foreign_toplevel_handle_v1_set_title(view->foreign, view->title.c_str());
        wlr_foreign_toplevel_handle_v1_set_app_id(view->foreign, view->app_id.c_str());
        if (view->output) {
            wlr_foreign_toplevel_handle_v1_output_enter(view->foreign,
                                                        view->output->wlr_output);
        }
        wlr_foreign_toplevel_handle_v1_set_fullscreen(view->foreign, view->fullscreen);
        wlr_foreign_toplevel_handle_v1_set_activated(view->foreign,
                                                     view == focused_view);
    }
}

void CompositorImpl::destroy_foreign_toplevel(View* view) {
    if (view && view->foreign) {
        wl_list_remove(&view->foreign_activate.link);
        wl_list_remove(&view->foreign_close.link);
        wlr_foreign_toplevel_handle_v1_destroy(view->foreign);
        view->foreign = nullptr;
    }
}

void CompositorImpl::notify_state() {
    if (ipc) {
        ipc->broadcast_state();
    }
}

// ---------------------------------------------------------------------------
// Initialization / teardown / event loop
// ---------------------------------------------------------------------------

bool CompositorImpl::init() {
    wlr_log_init(WLR_INFO, nullptr);

    display = wl_display_create();
    if (!display) {
        log_error("Failed to create Wayland display");
        return false;
    }

    auto* loop = wl_display_get_event_loop(display);
    if (sigprocmask(SIG_SETMASK, nullptr, &original_signal_mask) < 0) {
        log_error("Failed to read the signal mask");
        return false;
    }
    const auto on_signal = [](int, void* data) {
        static_cast<CompositorImpl*>(data)->terminate();
        return 0;
    };
    interrupt_source = wl_event_loop_add_signal(loop, SIGINT, on_signal, this);
    terminate_source = wl_event_loop_add_signal(loop, SIGTERM, on_signal, this);
    child_timer = wl_event_loop_add_timer(loop, reap_children, this);
    if (!interrupt_source || !terminate_source || !child_timer) {
        log_error("Failed to register session event sources");
        return false;
    }

    backend = wlr_backend_autocreate(loop, nullptr);
    if (!backend) {
        log_error("Failed to create wlroots backend");
        return false;
    }

    renderer = wlr_renderer_autocreate(backend);
    if (!renderer) {
        log_error("Failed to create wlroots renderer");
        return false;
    }
    if (!wlr_renderer_init_wl_display(renderer, display)) {
        log_error("Failed to initialize renderer on Wayland display");
        return false;
    }

    allocator = wlr_allocator_autocreate(backend, renderer);
    if (!allocator) {
        log_error("Failed to create wlroots allocator");
        return false;
    }

    compositor = wlr_compositor_create(display, 6, renderer);
    wlr_subcompositor_create(display);
    wlr_data_device_manager_create(display);
    wlr_primary_selection_v1_device_manager_create(display);
    wlr_data_control_manager_v1_create(display);
    wlr_xdg_activation_v1_create(display);
    if (!compositor) {
        log_error("Failed to create wlroots compositor");
        return false;
    }

    output_layout = wlr_output_layout_create(display);
    if (!output_layout) {
        log_error("Failed to create output layout");
        return false;
    }

    scene = wlr_scene_create();
    if (!scene) {
        log_error("Failed to create wlroots scene");
        return false;
    }
    scene_layout = wlr_scene_attach_output_layout(scene, output_layout);

    background_tree = wlr_scene_tree_create(&scene->tree);
    bottom_tree = wlr_scene_tree_create(&scene->tree);
    window_tree = wlr_scene_tree_create(&scene->tree);
    top_tree = wlr_scene_tree_create(&scene->tree);
    overlay_tree = wlr_scene_tree_create(&scene->tree);
    fullscreen_tree = wlr_scene_tree_create(&scene->tree);
    if (!scene_layout || !background_tree || !bottom_tree || !window_tree ||
        !top_tree || !overlay_tree || !fullscreen_tree) {
        log_error("Failed to create scene layers");
        return false;
    }

    xdg_shell = wlr_xdg_shell_create(display, 5);
    if (!xdg_shell) {
        log_error("Failed to create xdg-shell");
        return false;
    }
    new_xdg_toplevel.notify = handle_new_xdg_toplevel;
    wl_signal_add(&xdg_shell->events.new_toplevel, &new_xdg_toplevel);
    new_xdg_popup.notify = handle_new_xdg_popup;
    wl_signal_add(&xdg_shell->events.new_popup, &new_xdg_popup);

    xdg_decoration_manager = wlr_xdg_decoration_manager_v1_create(display);
    if (xdg_decoration_manager) {
        decoration_new_toplevel.notify = handle_new_decoration;
        wl_signal_add(&xdg_decoration_manager->events.new_toplevel_decoration,
                      &decoration_new_toplevel);
    }

    layer_shell = wlr_layer_shell_v1_create(display, 4);
    if (!layer_shell) {
        log_error("Failed to create layer-shell");
        return false;
    }
    new_layer_surface.notify = handle_new_layer_surface;
    wl_signal_add(&layer_shell->events.new_surface, &new_layer_surface);

    seat = wlr_seat_create(display, "seat0");
    if (!seat) {
        log_error("Failed to create seat");
        return false;
    }
    seat_request_cursor.notify = handle_seat_request_cursor;
    wl_signal_add(&seat->events.request_set_cursor, &seat_request_cursor);
    seat_request_selection.notify = handle_seat_request_selection;
    wl_signal_add(&seat->events.request_set_selection, &seat_request_selection);
    seat_request_primary_selection.notify = handle_seat_request_primary_selection;
    wl_signal_add(&seat->events.request_set_primary_selection,
                  &seat_request_primary_selection);

    cursor = wlr_cursor_create();
    if (!cursor) {
        log_error("Failed to create cursor");
        return false;
    }
    wlr_cursor_attach_output_layout(cursor, output_layout);
    cursor_mgr = wlr_xcursor_manager_create(nullptr, 24);
    if (!cursor_mgr) {
        log_error("Failed to create xcursor manager");
        return false;
    }
    wlr_xcursor_manager_load(cursor_mgr, 1.0f);
    cursor_motion.notify = handle_cursor_motion;
    wl_signal_add(&cursor->events.motion, &cursor_motion);
    cursor_motion_absolute.notify = handle_cursor_motion_absolute;
    wl_signal_add(&cursor->events.motion_absolute, &cursor_motion_absolute);
    cursor_button.notify = handle_cursor_button;
    wl_signal_add(&cursor->events.button, &cursor_button);
    cursor_axis.notify = handle_cursor_axis;
    wl_signal_add(&cursor->events.axis, &cursor_axis);
    cursor_frame.notify = handle_cursor_frame;
    wl_signal_add(&cursor->events.frame, &cursor_frame);

    backend_new_output.notify = handle_new_output;
    wl_signal_add(&backend->events.new_output, &backend_new_output);
    backend_new_input.notify = handle_new_input;
    wl_signal_add(&backend->events.new_input, &backend_new_input);

    screencopy_manager = wlr_screencopy_manager_v1_create(display);
    foreign_manager = wlr_foreign_toplevel_manager_v1_create(display);
    output_manager = wlr_output_manager_v1_create(display);
    xdg_output_manager = wlr_xdg_output_manager_v1_create(display, output_layout);
    idle_notifier = wlr_idle_notifier_v1_create(display);
    idle_inhibit = wlr_idle_inhibit_v1_create(display);
    fractional_scale_manager = wlr_fractional_scale_manager_v1_create(display, 1);

    const char* disable_xwayland = getenv("SILENWM_DISABLE_XWAYLAND");
    if (!disable_xwayland || std::string_view(disable_xwayland) != "1") {
        xwayland = wlr_xwayland_create(display, compositor, false);
    }
    if (xwayland) {
        wlr_xwayland_set_seat(xwayland, seat);
        xwayland_new_surface.notify = handle_xwayland_surface;
        wl_signal_add(&xwayland->events.new_surface, &xwayland_new_surface);
    }

    const char* socket = wl_display_add_socket_auto(display);
    if (!socket) {
        log_error("Failed to create Wayland socket");
        return false;
    }
    socket_name = socket;
    log_info("Wayland socket: {}", socket_name);

    animation_timer = wl_event_loop_add_timer(loop, handle_animation_timer, this);
    if (animation_timer) {
        wl_event_source_timer_update(animation_timer, 0);
    }

    ipc = std::make_unique<IpcServer>(owner);
    if (!ipc->start()) {
        log_warn("IPC server failed to start; continuing without IPC");
    }

    if (!wlr_backend_start(backend)) {
        log_error("Failed to start wlroots backend");
        return false;
    }

    log_info("SilenWM started on WAYLAND_DISPLAY={}", socket_name);
    if (xwayland) {
        log_info("XWayland display: {}", xwayland->display_name);
    }
    notify_state();
    return true;
}

int CompositorImpl::run() {
    if (!init()) {
        return 1;
    }
    wl_display_run(display);
    return 0;
}

void CompositorImpl::destroy() {
    ipc.reset();
    for (auto* source : {animation_timer, child_timer, interrupt_source, terminate_source}) {
        if (source) {
            wl_event_source_remove(source);
        }
    }
    animation_timer = nullptr;

    // Destruction emits signals that still reference our view and input objects.
    if (xwayland) {
        wl_list_remove(&xwayland_new_surface.link);
        wlr_xwayland_destroy(xwayland);
        xwayland = nullptr;
    }

    if (display) {
        wl_display_destroy_clients(display);
    }
    for (auto* listener : {&backend_new_output, &backend_new_input, &cursor_motion,
            &cursor_motion_absolute, &cursor_button, &cursor_axis, &cursor_frame,
            &seat_request_cursor, &seat_request_selection, &seat_request_primary_selection,
            &new_xdg_toplevel, &new_xdg_popup, &new_layer_surface, &decoration_new_toplevel}) {
        if (listener->link.prev) {
            wl_list_remove(&listener->link);
        }
    }
    if (backend) {
        wlr_backend_destroy(backend);
        backend = nullptr;
    }
    if (scene) {
        wlr_scene_node_destroy(&scene->tree.node);
        scene = nullptr;
    }
    if (cursor_mgr) {
        wlr_xcursor_manager_destroy(cursor_mgr);
        cursor_mgr = nullptr;
    }
    if (cursor) {
        wlr_cursor_destroy(cursor);
        cursor = nullptr;
    }
    if (allocator) {
        wlr_allocator_destroy(allocator);
        allocator = nullptr;
    }
    if (renderer) {
        wlr_renderer_destroy(renderer);
        renderer = nullptr;
    }
    if (display) {
        wl_display_destroy(display);
        display = nullptr;
    }
}

// ---------------------------------------------------------------------------
// Keybindings
// ---------------------------------------------------------------------------

void CompositorImpl::rebuild_bindings() {
    bindings.clear();
    const auto& keys = config().keybindings;
    auto add = [&](const std::string& spec, Action action, int arg) {
        Binding binding{};
        if (parse_binding(spec, &binding)) {
            binding.action = action;
            binding.arg = arg;
            bindings.push_back(binding);
        } else if (!spec.empty()) {
            log_warn("Invalid keybinding: {}", spec);
        }
    };

    add(keys.terminal, Action::Terminal, 0);
    add(keys.launcher, Action::Launcher, 0);
    add(keys.close_window, Action::CloseWindow, 0);
    add(keys.toggle_floating, Action::ToggleFloating, 0);
    add(keys.toggle_fullscreen, Action::ToggleFullscreen, 0);
    add(keys.focus_left, Action::FocusLeft, 0);
    add(keys.focus_right, Action::FocusRight, 0);
    add(keys.focus_up, Action::FocusUp, 0);
    add(keys.focus_down, Action::FocusDown, 0);
    add(keys.move_left, Action::MoveLeft, 0);
    add(keys.move_right, Action::MoveRight, 0);
    add(keys.move_up, Action::MoveUp, 0);
    add(keys.move_down, Action::MoveDown, 0);
    add(keys.open_settings, Action::Settings, 0);
    add(keys.reload_config, Action::ReloadConfig, 0);
    add(keys.lock_screen, Action::LockScreen, 0);
    add(keys.quit, Action::Quit, 0);

    const std::string* switches[] = {
        &keys.workspace_1, &keys.workspace_2, &keys.workspace_3,
        &keys.workspace_4, &keys.workspace_5, &keys.workspace_6,
        &keys.workspace_7, &keys.workspace_8, &keys.workspace_9,
    };
    const std::string* moves[] = {
        &keys.move_to_workspace_1, &keys.move_to_workspace_2, &keys.move_to_workspace_3,
        &keys.move_to_workspace_4, &keys.move_to_workspace_5, &keys.move_to_workspace_6,
        &keys.move_to_workspace_7, &keys.move_to_workspace_8, &keys.move_to_workspace_9,
    };
    for (int i = 0; i < 9; ++i) {
        add(*switches[i], Action::SwitchWorkspace, i + 1);
        add(*moves[i], Action::MoveToWorkspace, i + 1);
    }
}

const Binding* CompositorImpl::find_keybinding(uint32_t mods, xkb_keysym_t sym) const {
    const auto normalized = xkb_keysym_to_lower(sym);
    for (const Binding& binding : bindings) {
        if (binding.sym == normalized && binding.mods == mods) {
            return &binding;
        }
    }
    return nullptr;
}

void CompositorImpl::execute_action(const Binding& binding) {
    Output* output = focused_or_first_output();
    View* view = focused_view;
    switch (binding.action) {
    case Action::Spawn:
        spawn_command(binding.command);
        break;
    case Action::Terminal:
        spawn_command(config().keybindings.terminal_command);
        break;
    case Action::Launcher:
        spawn_command(config().keybindings.launcher_command);
        break;
    case Action::CloseWindow:
        close_view(view);
        break;
    case Action::ToggleFloating:
        toggle_floating(view);
        break;
    case Action::ToggleFullscreen:
        toggle_fullscreen(view);
        break;
    case Action::FocusLeft:
    case Action::FocusRight:
    case Action::FocusUp:
    case Action::FocusDown: {
        const auto direction = binding.action == Action::FocusLeft ? Direction::Left :
                               binding.action == Action::FocusRight ? Direction::Right :
                               binding.action == Action::FocusUp ? Direction::Up : Direction::Down;
        if (config().layout.mode == "monocle") {
            focus_next(output, direction == Direction::Left || direction == Direction::Up ? -1 : 1);
        } else if (View* neighbor = directional_neighbor(output, direction, false)) {
            focus_view(neighbor, true);
        }
        break;
    }
    case Action::MoveLeft:
        move_focused(output, Direction::Left);
        break;
    case Action::MoveRight:
        move_focused(output, Direction::Right);
        break;
    case Action::MoveUp:
        move_focused(output, Direction::Up);
        break;
    case Action::MoveDown:
        move_focused(output, Direction::Down);
        break;
    case Action::SwitchWorkspace:
        focus_workspace(output, binding.arg - 1);
        break;
    case Action::MoveToWorkspace:
        move_view_to_workspace(view, binding.arg - 1);
        break;
    case Action::Settings:
        spawn_command(config().keybindings.settings_command);
        break;
    case Action::ReloadConfig:
        reload_config();
        break;
    case Action::LockScreen:
        spawn_command(config().keybindings.lock_command);
        break;
    case Action::Quit:
        terminate();
        break;
    case Action::None:
        break;
    }
}

bool CompositorImpl::reload_config() {
    if (!config_manager.reload()) {
        return false;
    }
    rebuild_bindings();
    for (auto& keyboard : keyboards) {
        apply_keyboard_config(keyboard.get());
    }
    arrange_all();
    log_info("Configuration reloaded");
    notify_state();
    return true;
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

void CompositorImpl::apply_keyboard_config(Keyboard* keyboard) {
    if (!keyboard || !keyboard->wlr_keyboard) {
        return;
    }
    xkb_rule_names names{};
    names.rules = config().input.keyboard.rules.c_str();
    names.model = config().input.keyboard.model.c_str();
    names.layout = config().input.keyboard.layout.c_str();
    names.variant = config().input.keyboard.variant.c_str();
    names.options = config().input.keyboard.options.c_str();

    xkb_keymap* keymap = xkb_keymap_new_from_names(keyboard->xkb_context, &names,
                                                   XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (keymap) {
        wlr_keyboard_set_keymap(keyboard->wlr_keyboard, keymap);
        xkb_keymap_unref(keymap);
    } else {
        log_warn("Failed to compile keyboard keymap; using default");
        xkb_keymap* fallback = xkb_keymap_new_from_names(
            keyboard->xkb_context, nullptr, XKB_KEYMAP_COMPILE_NO_FLAGS);
        if (fallback) {
            wlr_keyboard_set_keymap(keyboard->wlr_keyboard, fallback);
            xkb_keymap_unref(fallback);
        }
    }
    wlr_keyboard_set_repeat_info(keyboard->wlr_keyboard,
                                 config().input.keyboard.repeat_rate,
                                 config().input.keyboard.repeat_delay);
}

void CompositorImpl::enter_keyboard(wlr_surface* surface) {
    auto* active = wlr_seat_get_keyboard(seat);
    if (!active || !surface) {
        return;
    }
    const auto keyboard = std::find_if(keyboards.begin(), keyboards.end(),
        [active](const auto& candidate) { return candidate->wlr_keyboard == active; });
    uint32_t keycodes[WLR_KEYBOARD_KEYS_CAP];
    size_t count = 0;
    for (size_t i = 0; i < active->num_keycodes; ++i) {
        const auto key = active->keycodes[i];
        if (keyboard == keyboards.end() || key >= KEY_CNT || !(*keyboard)->consumed_keys[key]) {
            keycodes[count++] = key;
        }
    }
    wlr_seat_keyboard_notify_enter(seat, surface, keycodes, count, &active->modifiers);
}

void CompositorImpl::process_key(Keyboard& keyboard, const wlr_keyboard_key_event& event) {
    auto* device = keyboard.wlr_keyboard;
    if (event.keycode >= keyboard.consumed_keys.size()) {
        wlr_seat_keyboard_notify_key(seat, event.time_msec, event.keycode, event.state);
        return;
    }
    bool& consumed = keyboard.consumed_keys[event.keycode];
    if (consumed) {
        if (event.state == WL_KEYBOARD_KEY_STATE_RELEASED) {
            consumed = false;
        }
        return;
    }
    if (event.state == WL_KEYBOARD_KEY_STATE_PRESSED && device->xkb_state && device->keymap) {
        constexpr uint32_t allowed_mods = WLR_MODIFIER_LOGO | WLR_MODIFIER_SHIFT |
                                          WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT;
        const uint32_t mods = wlr_keyboard_get_modifiers(device) & allowed_mods;
        const xkb_keycode_t keycode = event.keycode + 8;
        const auto sym = xkb_state_key_get_one_sym(device->xkb_state, keycode);
        const Binding* binding = find_keybinding(mods, sym);
        if (!binding && (mods & WLR_MODIFIER_SHIFT)) {
            const auto group = xkb_state_key_get_layout(device->xkb_state, keycode);
            const xkb_keysym_t* base_syms = nullptr;
            const int count = xkb_keymap_key_get_syms_by_level(
                device->keymap, keycode, group, 0, &base_syms);
            for (int i = 0; i < count && !binding; ++i) {
                binding = find_keybinding(mods, base_syms[i]);
            }
        }
        if (binding) {
            consumed = true;
            execute_action(*binding);
            return;
        }
    }
    wlr_seat_keyboard_notify_key(seat, event.time_msec, event.keycode, event.state);
}

void CompositorImpl::process_cursor_motion(uint32_t time) {
    if (!cursor) {
        return;
    }
    if (cursor_mode == CursorMode::Move && grabbed_view) {
        double x = cursor->x - grab_x;
        double y = cursor->y - grab_y;
        grabbed_view->target.x = static_cast<int>(x);
        grabbed_view->target.y = static_cast<int>(y);
        wlr_scene_node_set_position(&grabbed_view->group->node,
                                    grabbed_view->target.x, grabbed_view->target.y);
        update_border(grabbed_view);
        return;
    }
    if (cursor_mode == CursorMode::Resize && grabbed_view) {
        double dx = cursor->x - grab_x;
        double dy = cursor->y - grab_y;
        wlr_box box = grab_geobox;
        if (resize_edges & WLR_EDGE_TOP) {
            box.height = std::max(static_cast<int>(grab_geobox.height - dy), kMinWindowSize);
            box.y += grab_geobox.height - box.height;
        } else if (resize_edges & WLR_EDGE_BOTTOM) {
            box.height = std::max(static_cast<int>(grab_geobox.height + dy), kMinWindowSize);
        }
        if (resize_edges & WLR_EDGE_LEFT) {
            box.width = std::max(static_cast<int>(grab_geobox.width - dx), kMinWindowSize);
            box.x += grab_geobox.width - box.width;
        } else if (resize_edges & WLR_EDGE_RIGHT) {
            box.width = std::max(static_cast<int>(grab_geobox.width + dx), kMinWindowSize);
        }
        apply_geometry(grabbed_view, box, false);
        return;
    }

    double sx = 0;
    double sy = 0;
    View* view = nullptr;
    wlr_surface* surface = surface_at(cursor->x, cursor->y, &sx, &sy, &view, nullptr);

    if (view && config().window_management.focus_follows_mouse && view->mapped &&
        !view->override_redirect && view != focused_view && view->output &&
        view->workspace == view->output->active_workspace) {
        focus_view(view, true);
    }
    if (surface) {
        if (surface != seat->pointer_state.focused_surface) {
            wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");
        }
        wlr_seat_pointer_notify_enter(seat, surface, sx, sy);
        wlr_seat_pointer_notify_motion(seat, time, sx, sy);
    } else {
        wlr_seat_pointer_clear_focus(seat);
        wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");
    }
}

void CompositorImpl::process_cursor_button(uint32_t time, uint32_t button, uint32_t state) {
    if (state == WL_POINTER_BUTTON_STATE_PRESSED && cursor_mode == CursorMode::Passthrough) {
        double sx = 0;
        double sy = 0;
        View* view = nullptr;
        surface_at(cursor->x, cursor->y, &sx, &sy, &view, nullptr);
        if (view && !view->override_redirect) {
            focus_view(view, true);
            auto* keyboard = wlr_seat_get_keyboard(seat);
            const uint32_t mods = keyboard ? wlr_keyboard_get_modifiers(keyboard) : 0;
            if (view->floating && !view->fullscreen && (mods & WLR_MODIFIER_LOGO) &&
                (button == BTN_LEFT || button == BTN_RIGHT)) {
                if (button == BTN_LEFT) {
                    begin_interactive(view, CursorMode::Move, 0);
                } else {
                    const uint32_t horizontal = cursor->x < view->target.x + view->target.width / 2.0
                        ? WLR_EDGE_LEFT : WLR_EDGE_RIGHT;
                    const uint32_t vertical = cursor->y < view->target.y + view->target.height / 2.0
                        ? WLR_EDGE_TOP : WLR_EDGE_BOTTOM;
                    begin_interactive(view, CursorMode::Resize, horizontal | vertical);
                }
                compositor_grab_button = button;
                return;
            }
        }
    }

    if (state == WL_POINTER_BUTTON_STATE_RELEASED && button == compositor_grab_button) {
        compositor_grab_button = 0;
        reset_cursor_mode();
        process_cursor_motion(time);
        return;
    }
    wlr_seat_pointer_notify_button(seat, time, button,
                                   static_cast<wl_pointer_button_state>(state));
    if (state == WL_POINTER_BUTTON_STATE_RELEASED && !compositor_grab_button &&
        cursor_mode != CursorMode::Passthrough) {
        reset_cursor_mode();
        process_cursor_motion(time);
    }
}

bool CompositorImpl::spawn_command(const std::string& command) {
    if (command.empty()) {
        return false;
    }
    log_info("Spawning: {}", command);
    pid_t pid = fork();
    if (pid < 0) {
        log_error("fork() failed while spawning '{}'", command);
        return false;
    }
    if (pid == 0) {
        sigprocmask(SIG_SETMASK, &original_signal_mask, nullptr);
        setenv("WAYLAND_DISPLAY", socket_name.c_str(), 1);
        unsetenv("WAYLAND_SOCKET");
        unsetenv("DISPLAY");
        if (xwayland && xwayland->server) {
            setenv("DISPLAY", xwayland->display_name, 1);
        }
        unsetenv("SILENWM_SOCKET");
        if (ipc && !ipc->socket_path().empty()) {
            setenv("SILENWM_SOCKET", ipc->socket_path().c_str(), 1);
        }
        setsid();
        execl("/bin/sh", "sh", "-c", command.c_str(), nullptr);
        _exit(127);
    }
    children.push_back(pid);
    if (children.size() == 1) {
        wl_event_source_timer_update(child_timer, 250);
    }
    return true;
}

int CompositorImpl::reap_children(void* data) {
    auto* impl = static_cast<CompositorImpl*>(data);
    std::erase_if(impl->children, [](pid_t pid) {
        const auto result = waitpid(pid, nullptr, WNOHANG);
        return result == pid || (result < 0 && errno == ECHILD);
    });
    if (!impl->children.empty()) {
        wl_event_source_timer_update(impl->child_timer, 250);
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Static event callbacks
// ---------------------------------------------------------------------------

void CompositorImpl::handle_new_output(wl_listener* listener, void* data) {
    CompositorImpl* impl = wl_container_of(listener, impl, backend_new_output);
    impl->add_output(static_cast<wlr_output*>(data));
}

void CompositorImpl::add_output(wlr_output* wlr_output) {
    const MonitorConfig::MonitorRule* rule = nullptr;
    for (const auto& candidate : config().monitors.rules) {
        if (candidate.name == wlr_output->name) {
            rule = &candidate;
            break;
        }
    }

    if (!wlr_output_init_render(wlr_output, allocator, renderer)) {
        log_error("Failed to initialize renderer for output {}", wlr_output->name);
        return;
    }

    wlr_output_state state{};
    wlr_output_state_init(&state);
    wlr_output_state_set_enabled(&state, true);
    if (rule && !rule->enabled) {
        wlr_output_state_set_enabled(&state, false);
        wlr_output_commit_state(wlr_output, &state);
        wlr_output_state_finish(&state);
        return;
    }
    if (rule) {
        if (rule->scale > 0.0f) {
            wlr_output_state_set_scale(&state, rule->scale);
        }
        wlr_output_state_set_transform(&state, static_cast<wl_output_transform>(rule->transform));
        if (rule->width > 0 && rule->height > 0) {
            wlr_output_state_set_custom_mode(&state, rule->width, rule->height,
                                             static_cast<int32_t>(rule->refresh_rate * 1000.0f));
        }
    }
    if (!(state.committed & WLR_OUTPUT_STATE_MODE)) {
        if (auto* preferred = wlr_output_preferred_mode(wlr_output)) {
            wlr_output_state_set_mode(&state, preferred);
        }
    }
    const bool configured = wlr_output_commit_state(wlr_output, &state);
    wlr_output_state_finish(&state);
    if (!configured) {
        log_warn("Failed to configure output {}", wlr_output->name);
        return;
    }

    auto output = std::make_unique<Output>();
    output->impl = this;
    output->wlr_output = wlr_output;
    output->name = wlr_output->name;
    output->active_workspace = 0;
    output->scene_output = wlr_scene_output_create(scene, wlr_output);
    if (rule) {
        output->layout_output = wlr_output_layout_add(output_layout, wlr_output,
                                                       rule->x, rule->y);
    } else {
        output->layout_output = wlr_output_layout_add_auto(output_layout, wlr_output);
    }
    if (scene_layout && output->layout_output && output->scene_output) {
        wlr_scene_output_layout_add_output(scene_layout, output->layout_output,
                                           output->scene_output);
    }

    wlr_box full{};
    wlr_output_layout_get_box(output_layout, wlr_output, &full);
    float background[4];
    color_array(config().appearance.background, background);
    output->background = wlr_scene_rect_create(background_tree, full.width, full.height,
                                               background);
    wlr_scene_node_set_position(&output->background->node, full.x, full.y);

    const int workspace_count = std::max(config().workspaces.count, 1);
    for (int i = 0; i < workspace_count; ++i) {
        auto workspace = std::make_unique<Workspace>();
        workspace->index = i;
        output->workspaces.push_back(std::move(workspace));
    }

    output->destroy.notify = handle_output_destroy;
    wl_signal_add(&wlr_output->events.destroy, &output->destroy);
    output->frame.notify = handle_output_frame;
    wl_signal_add(&wlr_output->events.frame, &output->frame);
    output->request_state.notify = handle_output_request_state;
    wl_signal_add(&wlr_output->events.request_state, &output->request_state);

    Output* raw = output.get();
    outputs.push_back(std::move(output));
    if (!focused_output) {
        focused_output = raw;
    }
    update_visibility(raw);
    arrange_output(raw);
    focus_workspace(raw, 0);
    log_info("Output added: {} ({}x{})", raw->name, full.width, full.height);
    notify_state();
}

void CompositorImpl::handle_output_destroy(wl_listener* listener, void* data) {
    Output* output = wl_container_of(listener, output, destroy);
    CompositorImpl* impl = output->impl;
    wlr_output* wlr_out = static_cast<wlr_output*>(data);
    log_info("Output removed: {}", output->name);

    while (true) {
        auto layer = std::find_if(impl->layer_surfaces.begin(), impl->layer_surfaces.end(),
                                  [output](const auto& layer) { return layer->output == output; });
        if (layer == impl->layer_surfaces.end()) {
            break;
        }
        (*layer)->output = nullptr;
        wlr_layer_surface_v1_destroy((*layer)->surface);
    }

    Output* fallback = nullptr;
    for (auto& candidate : impl->outputs) {
        if (candidate.get() != output) {
            fallback = candidate.get();
            break;
        }
    }
    for (auto& view : impl->views) {
        if (view->output == output) {
            view->output = nullptr;
            if (fallback && view->mapped) {
                impl->add_view_to_workspace(view.get(), fallback,
                                            fallback->active_workspace);
                impl->update_foreign_toplevel(view.get());
            } else if (view->group) {
                wlr_scene_node_set_enabled(&view->group->node, false);
            }
        }
    }
    if (impl->focused_output == output) {
        impl->focused_output = fallback;
    }
    if (impl->focused_view && impl->focused_view->output == nullptr) {
        impl->focused_view = nullptr;
    }

    wl_list_remove(&output->destroy.link);
    wl_list_remove(&output->frame.link);
    wl_list_remove(&output->request_state.link);
    if (output->background) {
        wlr_scene_node_destroy(&output->background->node);
        output->background = nullptr;
    }
    if (output->scene_output) {
        wlr_scene_output_destroy(output->scene_output);
        output->scene_output = nullptr;
    }
    wlr_output_layout_remove(impl->output_layout, wlr_out);
    impl->outputs.erase(
        std::remove_if(impl->outputs.begin(), impl->outputs.end(),
                       [output](const std::unique_ptr<Output>& candidate) {
                           return candidate.get() == output;
                       }),
        impl->outputs.end());
    impl->arrange_all();
    impl->notify_state();
}

void CompositorImpl::handle_output_frame(wl_listener* listener, void* data) {
    Output* output = wl_container_of(listener, output, frame);
    if (!output->scene_output) {
        return;
    }
    wlr_scene_output_commit(output->scene_output, nullptr);
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    wlr_scene_output_send_frame_done(output->scene_output, &now);
    (void)data;
}

void CompositorImpl::handle_output_request_state(wl_listener* listener, void* data) {
    Output* output = wl_container_of(listener, output, request_state);
    const auto* event = static_cast<const wlr_output_event_request_state*>(data);
    if (!wlr_output_commit_state(output->wlr_output, event->state)) {
        log_warn("Failed to apply backend state for output {}", output->name);
        return;
    }
    output->impl->arrange_all();
    output->impl->notify_state();
}

void CompositorImpl::handle_new_input(wl_listener* listener, void* data) {
    CompositorImpl* impl = wl_container_of(listener, impl, backend_new_input);
    auto* device = static_cast<wlr_input_device*>(data);
    impl->add_input(device);
}

void CompositorImpl::add_input(wlr_input_device* device) {
    if (!device) {
        return;
    }
    switch (device->type) {
    case WLR_INPUT_DEVICE_KEYBOARD: {
        auto keyboard = std::make_unique<Keyboard>();
        keyboard->impl = this;
        keyboard->wlr_keyboard = wlr_keyboard_from_input_device(device);
        keyboard->xkb_context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
        if (!keyboard->xkb_context) {
            log_error("Failed to create xkb context");
            return;
        }
        apply_keyboard_config(keyboard.get());

        keyboard->modifiers.notify = handle_keyboard_modifiers;
        wl_signal_add(&keyboard->wlr_keyboard->events.modifiers, &keyboard->modifiers);
        keyboard->key.notify = handle_keyboard_key;
        wl_signal_add(&keyboard->wlr_keyboard->events.key, &keyboard->key);
        keyboard->destroy.notify = handle_keyboard_destroy;
        wl_signal_add(&device->events.destroy, &keyboard->destroy);

        wlr_seat_set_keyboard(seat, keyboard->wlr_keyboard);
        keyboards.push_back(std::move(keyboard));
        break;
    }
    case WLR_INPUT_DEVICE_POINTER: {
        wlr_cursor_attach_input_device(cursor, device);
        if (wlr_input_device_is_libinput(device)) {
            auto* libinput = wlr_libinput_get_device_handle(device);
            if (libinput) {
                libinput_device_config_tap_set_enabled(
                    libinput, config().input.mouse.tap_to_click
                                  ? LIBINPUT_CONFIG_TAP_ENABLED
                                  : LIBINPUT_CONFIG_TAP_DISABLED);
                libinput_device_config_accel_set_speed(libinput,
                                                       config().input.mouse.sensitivity);
                libinput_device_config_scroll_set_natural_scroll_enabled(
                    libinput, config().input.mouse.natural_scrolling ? 1 : 0);
            }
        }
        break;
    }
    default:
        break;
    }

    uint32_t caps = WL_SEAT_CAPABILITY_POINTER;
    if (!keyboards.empty()) {
        caps |= WL_SEAT_CAPABILITY_KEYBOARD;
    }
    wlr_seat_set_capabilities(seat, caps);
}

void CompositorImpl::handle_keyboard_modifiers(wl_listener* listener, void* data) {
    Keyboard* keyboard = wl_container_of(listener, keyboard, modifiers);
    CompositorImpl* impl = keyboard->impl;
    wlr_seat_set_keyboard(impl->seat, keyboard->wlr_keyboard);
    if (impl->focused_layer && impl->focused_layer->surface) {
        wlr_seat_keyboard_notify_modifiers(impl->seat,
                                           &keyboard->wlr_keyboard->modifiers);
        return;
    }
    wlr_seat_keyboard_notify_modifiers(impl->seat,
                                       &keyboard->wlr_keyboard->modifiers);
    (void)data;
}

void CompositorImpl::handle_keyboard_key(wl_listener* listener, void* data) {
    Keyboard* keyboard = wl_container_of(listener, keyboard, key);
    auto* event = static_cast<wlr_keyboard_key_event*>(data);
    CompositorImpl* impl = keyboard->impl;
    wlr_seat_set_keyboard(impl->seat, keyboard->wlr_keyboard);
    impl->process_key(*keyboard, *event);
}

void CompositorImpl::handle_keyboard_destroy(wl_listener* listener, void* data) {
    Keyboard* keyboard = wl_container_of(listener, keyboard, destroy);
    CompositorImpl* impl = keyboard->impl;
    wl_list_remove(&keyboard->modifiers.link);
    wl_list_remove(&keyboard->key.link);
    wl_list_remove(&keyboard->destroy.link);
    xkb_context_unref(keyboard->xkb_context);
    impl->keyboards.erase(
        std::remove_if(impl->keyboards.begin(), impl->keyboards.end(),
                       [keyboard](const std::unique_ptr<Keyboard>& candidate) {
                           return candidate.get() == keyboard;
                       }),
        impl->keyboards.end());
    uint32_t caps = WL_SEAT_CAPABILITY_POINTER;
    if (!impl->keyboards.empty()) {
        caps |= WL_SEAT_CAPABILITY_KEYBOARD;
    }
    wlr_seat_set_capabilities(impl->seat, caps);
    (void)data;
}

void CompositorImpl::handle_cursor_motion(wl_listener* listener, void* data) {
    CompositorImpl* impl = wl_container_of(listener, impl, cursor_motion);
    auto* event = static_cast<wlr_pointer_motion_event*>(data);
    wlr_cursor_move(impl->cursor, &event->pointer->base, event->delta_x,
                    event->delta_y);
    impl->process_cursor_motion(event->time_msec);
}

void CompositorImpl::handle_cursor_motion_absolute(wl_listener* listener, void* data) {
    CompositorImpl* impl = wl_container_of(listener, impl, cursor_motion_absolute);
    auto* event = static_cast<wlr_pointer_motion_absolute_event*>(data);
    wlr_cursor_warp_absolute(impl->cursor, &event->pointer->base, event->x, event->y);
    impl->process_cursor_motion(event->time_msec);
}

void CompositorImpl::handle_cursor_button(wl_listener* listener, void* data) {
    CompositorImpl* impl = wl_container_of(listener, impl, cursor_button);
    auto* event = static_cast<wlr_pointer_button_event*>(data);
    impl->process_cursor_button(event->time_msec, event->button, event->state);
}

void CompositorImpl::handle_cursor_axis(wl_listener* listener, void* data) {
    CompositorImpl* impl = wl_container_of(listener, impl, cursor_axis);
    auto* event = static_cast<wlr_pointer_axis_event*>(data);
    wlr_seat_pointer_notify_axis(impl->seat, event->time_msec, event->orientation,
                                 event->delta, event->delta_discrete, event->source,
                                 event->relative_direction);
}

void CompositorImpl::handle_cursor_frame(wl_listener* listener, void* data) {
    CompositorImpl* impl = wl_container_of(listener, impl, cursor_frame);
    wlr_seat_pointer_notify_frame(impl->seat);
    (void)data;
}

void CompositorImpl::handle_seat_request_cursor(wl_listener* listener, void* data) {
    CompositorImpl* impl = wl_container_of(listener, impl, seat_request_cursor);
    auto* event = static_cast<wlr_seat_pointer_request_set_cursor_event*>(data);
    if (impl->seat == event->seat_client->seat) {
        wlr_cursor_set_surface(impl->cursor, event->surface, event->hotspot_x,
                               event->hotspot_y);
    }
}

void CompositorImpl::handle_seat_request_selection(wl_listener* listener, void* data) {
    CompositorImpl* impl = wl_container_of(listener, impl, seat_request_selection);
    auto* event = static_cast<wlr_seat_request_set_selection_event*>(data);
    wlr_seat_set_selection(impl->seat, event->source, event->serial);
}

void CompositorImpl::handle_seat_request_primary_selection(wl_listener* listener, void* data) {
    CompositorImpl* impl = wl_container_of(listener, impl, seat_request_primary_selection);
    auto* event = static_cast<wlr_seat_request_set_primary_selection_event*>(data);
    wlr_seat_set_primary_selection(impl->seat, event->source, event->serial);
}

// ---------------------------------------------------------------------------
// XDG shell
// ---------------------------------------------------------------------------

void CompositorImpl::handle_new_xdg_toplevel(wl_listener* listener, void* data) {
    CompositorImpl* impl = wl_container_of(listener, impl, new_xdg_toplevel);
    auto* toplevel = static_cast<wlr_xdg_toplevel*>(data);
    log_info("New xdg toplevel: title='{}' app_id='{}'", toplevel->title ? toplevel->title : "", toplevel->app_id ? toplevel->app_id : "");

    auto view = std::make_unique<View>();
    view->impl = impl;
    view->id = impl->next_view_id++;
    view->kind = ViewKind::Xdg;
    view->xdg = toplevel;
    view->title = toplevel->title ? toplevel->title : "";
    view->app_id = toplevel->app_id ? toplevel->app_id : "";
    view->dialog = toplevel->parent != nullptr;
    view->floating = view->dialog;

    view->group = wlr_scene_tree_create(impl->window_tree);
    view->group->node.data = view.get();
    const int border_width = static_cast<int>(impl->config().appearance.border_width);
    float border_color[4];
    color_array(impl->config().appearance.unfocused_border, border_color);
    view->border = wlr_scene_rect_create(view->group, 1, 1, border_color);
    wlr_scene_node_set_position(&view->border->node, -border_width, -border_width);
    view->surface_tree = wlr_scene_xdg_surface_create(view->group, toplevel->base);
    toplevel->base->data = view->group;
    toplevel->base->surface->data = view->group;

    view->map.notify = handle_xdg_map;
    wl_signal_add(&toplevel->base->surface->events.map, &view->map);
    view->unmap.notify = handle_xdg_unmap;
    wl_signal_add(&toplevel->base->surface->events.unmap, &view->unmap);
    view->commit.notify = handle_xdg_commit;
    wl_signal_add(&toplevel->base->surface->events.commit, &view->commit);
    view->destroy.notify = handle_xdg_destroy;
    wl_signal_add(&toplevel->events.destroy, &view->destroy);

    view->request_move.notify = handle_xdg_request_move;
    wl_signal_add(&toplevel->events.request_move, &view->request_move);
    view->request_resize.notify = handle_xdg_request_resize;
    wl_signal_add(&toplevel->events.request_resize, &view->request_resize);
    view->request_fullscreen.notify = handle_xdg_request_fullscreen;
    wl_signal_add(&toplevel->events.request_fullscreen, &view->request_fullscreen);
    view->request_maximize.notify = handle_xdg_request_maximize;
    wl_signal_add(&toplevel->events.request_maximize, &view->request_maximize);
    view->set_title.notify = handle_xdg_set_title;
    wl_signal_add(&toplevel->events.set_title, &view->set_title);
    view->set_app_id.notify = handle_xdg_set_app_id;
    wl_signal_add(&toplevel->events.set_app_id, &view->set_app_id);

    impl->views.push_back(std::move(view));
}

void CompositorImpl::handle_xdg_map(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, map);
    CompositorImpl* impl = view->impl;
    log_debug("XDG mapped title='{}' app_id='{}'", view->title, view->app_id);
    view->mapped = true;
    View* parent = view->xdg->parent
        ? impl->view_from_surface(view->xdg->parent->base->surface) : nullptr;
    view->dialog = view->xdg->parent != nullptr;
    view->floating = view->floating || view->dialog;
    auto* output = parent && parent->mapped ? parent->output : view->output;
    if (!output) {
        output = impl->focused_or_first_output();
    }
    if (output) {
        int workspace = output->active_workspace;
        if (parent && parent->mapped && parent->output == output) {
            workspace = parent->workspace;
        } else if (view->output == output) {
            workspace = view->workspace;
        }
        impl->add_view_to_workspace(view, output, workspace);
        if (view->dialog && output->usable.width > 0 && output->usable.height > 0) {
            const auto& area = output->usable;
            const auto& anchor = parent && parent->mapped ? parent->target : area;
            const auto& client = view->xdg->base->geometry;
            const int width = std::clamp(client.width, 1, area.width);
            const int height = std::clamp(client.height, 1, area.height);
            const int x = std::clamp(anchor.x + (anchor.width - width) / 2,
                                     area.x, area.x + area.width - width);
            const int y = std::clamp(anchor.y + (anchor.height - height) / 2,
                                     area.y, area.y + area.height - height);
            impl->apply_geometry(view, {x, y, width, height}, false);
        }
    }
    if (view->title.empty() && view->xdg && view->xdg->title) {
        view->title = view->xdg->title;
    }
    if (view->app_id.empty() && view->xdg && view->xdg->app_id) {
        view->app_id = view->xdg->app_id;
    }
    impl->update_foreign_toplevel(view);
    if (view->output) {
        impl->update_visibility(view->output);
        impl->retile(view->output);
        if (view->fullscreen != view->xdg->requested.fullscreen) {
            impl->toggle_fullscreen(view);
        }
    }
    if (!view->override_redirect) {
        impl->focus_view(view, true);
    }
    impl->notify_state();
    (void)data;
}

void CompositorImpl::unmap_view(View* view) {
    const bool was_focused = focused_view == view;
    view->mapped = false;
    if (view->fullscreen) {
        view->fullscreen = false;
        wlr_scene_node_reparent(&view->group->node, window_tree);
    }
    remove_view_from_workspace(view);
    destroy_foreign_toplevel(view);
    if (view->output) {
        update_visibility(view->output);
        retile(view->output);
    }
    if (was_focused) {
        wlr_seat_keyboard_clear_focus(seat);
        focus_next(view->output, 1);
    }
    notify_state();
}

void CompositorImpl::handle_xdg_unmap(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, unmap);
    view->impl->unmap_view(view);
    (void)data;
}

void CompositorImpl::handle_xdg_commit(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, commit);
    if (view->xdg && view->xdg->base->initial_commit) {
        wlr_xdg_toplevel_set_size(view->xdg, 0, 0);
    }
    (void)data;
}

void CompositorImpl::handle_xdg_destroy(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, destroy);
    CompositorImpl* impl = view->impl;
    wl_list_remove(&view->map.link);
    wl_list_remove(&view->unmap.link);
    wl_list_remove(&view->commit.link);
    wl_list_remove(&view->destroy.link);
    wl_list_remove(&view->request_move.link);
    wl_list_remove(&view->request_resize.link);
    wl_list_remove(&view->request_fullscreen.link);
    wl_list_remove(&view->request_maximize.link);
    wl_list_remove(&view->set_title.link);
    wl_list_remove(&view->set_app_id.link);
    view->xdg->base->data = nullptr;
    view->xdg->base->surface->data = nullptr;
    impl->remove_view_from_workspace(view);
    impl->destroy_foreign_toplevel(view);
    if (view->group) {
        wlr_scene_node_destroy(&view->group->node);
        view->group = nullptr;
    }
    if (impl->focused_view == view) {
        impl->focused_view = nullptr;
    }
    Output* output = view->output;
    impl->views.erase(
        std::remove_if(impl->views.begin(), impl->views.end(),
                       [view](const std::unique_ptr<View>& candidate) {
                           return candidate.get() == view;
                       }),
        impl->views.end());
    if (output) {
        impl->retile(output);
    }
    impl->notify_state();
    (void)data;
}

void CompositorImpl::handle_xdg_request_move(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, request_move);
    auto* event = static_cast<wlr_xdg_toplevel_move_event*>(data);
    if (wlr_seat_validate_pointer_grab_serial(view->impl->seat, view->xdg->base->surface,
                                             event->serial)) {
        view->impl->begin_interactive(view, CursorMode::Move, 0);
    }
}

void CompositorImpl::handle_xdg_request_resize(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, request_resize);
    auto* event = static_cast<wlr_xdg_toplevel_resize_event*>(data);
    if (wlr_seat_validate_pointer_grab_serial(view->impl->seat, view->xdg->base->surface,
                                             event->serial)) {
        view->impl->begin_interactive(view, CursorMode::Resize, event->edges);
    }
}

void CompositorImpl::handle_xdg_request_fullscreen(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, request_fullscreen);
    if (view->xdg && view->xdg->base->initialized) {
        if (view->mapped && view->output && view->fullscreen != view->xdg->requested.fullscreen) {
            view->impl->toggle_fullscreen(view);
        } else {
            wlr_xdg_surface_schedule_configure(view->xdg->base);
        }
    }
    (void)data;
}

void CompositorImpl::handle_xdg_request_maximize(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, request_maximize);
    if (view->xdg && view->xdg->base->initialized) {
        wlr_xdg_surface_schedule_configure(view->xdg->base);
    }
    (void)data;
}

void CompositorImpl::handle_xdg_set_title(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, set_title);
    if (view->xdg && view->xdg->title) {
        view->title = view->xdg->title;
        view->impl->update_foreign_toplevel(view);
        view->impl->notify_state();
    }
    (void)data;
}

void CompositorImpl::handle_xdg_set_app_id(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, set_app_id);
    if (view->xdg && view->xdg->app_id) {
        view->app_id = view->xdg->app_id;
        view->impl->update_foreign_toplevel(view);
        view->impl->notify_state();
    }
    (void)data;
}

void CompositorImpl::handle_xdg_associate(wl_listener* listener, void* data) {
    (void)listener;
    (void)data;
}

void CompositorImpl::handle_xdg_dissociate(wl_listener* listener, void* data) {
    (void)listener;
    (void)data;
}

void CompositorImpl::handle_new_xdg_popup(wl_listener* listener, void* data) {
    CompositorImpl* impl = wl_container_of(listener, impl, new_xdg_popup);
    auto* xdg_popup = static_cast<wlr_xdg_popup*>(data);
    if (xdg_popup->parent) {
        impl->add_popup(xdg_popup, static_cast<wlr_scene_tree*>(xdg_popup->parent->data));
    }
}

void CompositorImpl::add_popup(wlr_xdg_popup* xdg_popup, wlr_scene_tree* parent) {
    if (!parent || xdg_popup->base->data) {
        return;
    }
    auto* tree = wlr_scene_xdg_surface_create(parent, xdg_popup->base);
    if (!tree) {
        wl_resource_post_no_memory(xdg_popup->resource);
        return;
    }
    auto popup = std::make_unique<Popup>();
    popup->impl = this;
    popup->popup = xdg_popup;
    xdg_popup->base->data = tree;
    xdg_popup->base->surface->data = tree;

    popup->commit.notify = handle_popup_commit;
    wl_signal_add(&xdg_popup->base->surface->events.commit, &popup->commit);
    popup->destroy.notify = handle_popup_destroy;
    wl_signal_add(&xdg_popup->events.destroy, &popup->destroy);
    popups.push_back(std::move(popup));
}

void CompositorImpl::handle_popup_commit(wl_listener* listener, void* data) {
    Popup* popup = wl_container_of(listener, popup, commit);
    if (popup->popup->base->initial_commit) {
        wlr_xdg_surface_schedule_configure(popup->popup->base);
    }
    (void)data;
}

void CompositorImpl::handle_popup_destroy(wl_listener* listener, void* data) {
    Popup* popup = wl_container_of(listener, popup, destroy);
    CompositorImpl* impl = popup->impl;
    popup->popup->base->data = nullptr;
    popup->popup->base->surface->data = nullptr;
    wl_list_remove(&popup->commit.link);
    wl_list_remove(&popup->destroy.link);
    impl->popups.erase(
        std::remove_if(impl->popups.begin(), impl->popups.end(),
                       [popup](const std::unique_ptr<Popup>& candidate) {
                           return candidate.get() == popup;
                       }),
        impl->popups.end());
    (void)data;
}

void CompositorImpl::handle_new_decoration(wl_listener* listener, void* data) {
    (void)listener;
    auto* decoration = static_cast<wlr_xdg_toplevel_decoration_v1*>(data);
    if (decoration->toplevel->base->initialized) {
        wlr_xdg_toplevel_decoration_v1_set_mode(
            decoration, WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
    }
}

// ---------------------------------------------------------------------------
// Layer shell
// ---------------------------------------------------------------------------

void CompositorImpl::handle_new_layer_surface(wl_listener* listener, void* data) {
    CompositorImpl* impl = wl_container_of(listener, impl, new_layer_surface);
    auto* layer_surface = static_cast<wlr_layer_surface_v1*>(data);

    Output* output = layer_surface->output
                         ? impl->output_from_wlr(layer_surface->output)
                         : impl->focused_or_first_output();
    if (!output) {
        wlr_layer_surface_v1_destroy(layer_surface);
        return;
    }
    layer_surface->output = output->wlr_output;

    auto layer = std::make_unique<LayerSurface>();
    layer->impl = impl;
    layer->surface = layer_surface;
    layer->output = output;

    wlr_scene_tree* parent = impl->top_tree;
    switch (layer_surface->pending.layer) {
    case ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND:
        parent = impl->background_tree;
        break;
    case ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM:
        parent = impl->bottom_tree;
        break;
    case ZWLR_LAYER_SHELL_V1_LAYER_TOP:
        parent = impl->top_tree;
        break;
    case ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY:
        parent = impl->overlay_tree;
        break;
    }
    layer->scene = wlr_scene_layer_surface_v1_create(parent, layer_surface);
    if (!layer->scene) {
        wl_resource_post_no_memory(layer_surface->resource);
        wlr_layer_surface_v1_destroy(layer_surface);
        return;
    }
    layer->scene->tree->node.data = layer.get();
    layer_surface->surface->data = layer->scene->tree;

    layer->commit.notify = handle_layer_commit;
    wl_signal_add(&layer_surface->surface->events.commit, &layer->commit);
    layer->destroy.notify = handle_layer_destroy;
    wl_signal_add(&layer_surface->events.destroy, &layer->destroy);
    layer->new_popup.notify = handle_new_layer_popup;
    wl_signal_add(&layer_surface->events.new_popup, &layer->new_popup);

    impl->layer_surfaces.push_back(std::move(layer));
    impl->arrange_output(output);
}

void CompositorImpl::handle_new_layer_popup(wl_listener* listener, void* data) {
    LayerSurface* layer = wl_container_of(listener, layer, new_popup);
    layer->impl->add_popup(static_cast<wlr_xdg_popup*>(data), layer->scene->tree);
}

void CompositorImpl::handle_layer_commit(wl_listener* listener, void* data) {
    LayerSurface* layer = wl_container_of(listener, layer, commit);
    CompositorImpl* impl = layer->impl;
    if (!layer->output) {
        return;
    }
    impl->arrange_output(layer->output);
    if (layer->surface->surface->mapped &&
        layer->surface->current.keyboard_interactive !=
            ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE) {
        impl->enter_keyboard(layer->surface->surface);
        impl->focused_layer = layer;
    }
    (void)data;
}

void CompositorImpl::handle_layer_destroy(wl_listener* listener, void* data) {
    LayerSurface* layer = wl_container_of(listener, layer, destroy);
    CompositorImpl* impl = layer->impl;
    wl_list_remove(&layer->commit.link);
    wl_list_remove(&layer->destroy.link);
    wl_list_remove(&layer->new_popup.link);
    layer->surface->surface->data = nullptr;
    if (impl->focused_layer == layer) {
        impl->focused_layer = nullptr;
        if (impl->focused_view) {
            impl->focus_view(impl->focused_view, false);
        }
    }
    Output* output = layer->output;
    impl->layer_surfaces.erase(
        std::remove_if(impl->layer_surfaces.begin(), impl->layer_surfaces.end(),
                       [layer](const std::unique_ptr<LayerSurface>& candidate) {
                           return candidate.get() == layer;
                       }),
        impl->layer_surfaces.end());
    if (output) {
        impl->arrange_output(output);
    }
    (void)data;
}

// ---------------------------------------------------------------------------
// XWayland
// ---------------------------------------------------------------------------

void CompositorImpl::setup_x11_view(View* view) {
    if (!view || !view->x11 || !view->x11->surface || view->group) {
        return;
    }
    wlr_xwayland_surface* x11 = view->x11;
    view->group = wlr_scene_tree_create(window_tree);
    view->group->node.data = view;
    const int border_width = static_cast<int>(config().appearance.border_width);
    float border_color[4];
    color_array(config().appearance.unfocused_border, border_color);
    view->border = wlr_scene_rect_create(view->group, 1, 1, border_color);
    wlr_scene_node_set_position(&view->border->node, -border_width, -border_width);
    view->surface_tree = wlr_scene_subsurface_tree_create(view->group, x11->surface);

    view->x_map.notify = handle_x11_map;
    wl_signal_add(&x11->surface->events.map, &view->x_map);
    view->x_unmap.notify = handle_x11_unmap;
    wl_signal_add(&x11->surface->events.unmap, &view->x_unmap);
}

void CompositorImpl::handle_xwayland_surface(wl_listener* listener, void* data) {
    CompositorImpl* impl = wl_container_of(listener, impl, xwayland_new_surface);
    auto* x11 = static_cast<wlr_xwayland_surface*>(data);

    auto view = std::make_unique<View>();
    view->impl = impl;
    view->id = impl->next_view_id++;
    view->kind = ViewKind::X11;
    view->x11 = x11;
    view->override_redirect = x11->override_redirect;
    view->floating = x11->override_redirect || x11->parent != nullptr;
    view->dialog = x11->parent != nullptr;
    view->title = x11->title ? x11->title : "";
    view->app_id = x11->instance ? x11->instance : "";
    view->pid = x11->pid;
    x11->data = view.get();

    view->associate.notify = handle_x11_associate;
    wl_signal_add(&x11->events.associate, &view->associate);
    view->dissociate.notify = handle_x11_dissociate;
    wl_signal_add(&x11->events.dissociate, &view->dissociate);
    view->destroy.notify = handle_x11_destroy;
    wl_signal_add(&x11->events.destroy, &view->destroy);
    view->request_configure.notify = handle_x11_request_configure;
    wl_signal_add(&x11->events.request_configure, &view->request_configure);
    view->request_activate.notify = handle_x11_request_activate;
    wl_signal_add(&x11->events.request_activate, &view->request_activate);

    View* raw = view.get();
    impl->views.push_back(std::move(view));
    impl->setup_x11_view(raw);
}

void CompositorImpl::handle_x11_associate(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, associate);
    view->impl->setup_x11_view(view);
    (void)data;
}

void CompositorImpl::handle_x11_dissociate(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, dissociate);
    CompositorImpl* impl = view->impl;
    if (view->mapped) {
        impl->unmap_view(view);
    }
    if (view->group) {
        wl_list_remove(&view->x_map.link);
        wl_list_remove(&view->x_unmap.link);
        wlr_scene_node_destroy(&view->group->node);
        view->group = nullptr;
        view->border = nullptr;
        view->surface_tree = nullptr;
    }
    view->mapped = false;
    impl->remove_view_from_workspace(view);
    if (view->output) {
        impl->retile(view->output);
    }
    (void)data;
}

void CompositorImpl::handle_x11_map(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, x_map);
    CompositorImpl* impl = view->impl;
    view->mapped = true;
    view->dialog = view->x11->parent != nullptr;
    view->floating = view->floating || view->dialog;
    if (view->output) {
        impl->add_view_to_workspace(view, view->output, view->workspace);
    } else if (auto* output = impl->focused_or_first_output()) {
        impl->add_view_to_workspace(view, output, output->active_workspace);
    }
    if (view->floating && view->x11) {
        view->target = wlr_box{view->x11->x, view->x11->y, view->x11->width,
                               view->x11->height};
        if (view->target.width < kMinWindowSize) {
            view->target.width = kMinWindowSize;
        }
        if (view->target.height < kMinWindowSize) {
            view->target.height = kMinWindowSize;
        }
        wlr_scene_node_set_position(&view->group->node, view->target.x,
                                    view->target.y);
        view->impl->update_border(view);
    }
    impl->update_foreign_toplevel(view);
    if (view->output) {
        impl->update_visibility(view->output);
        impl->retile(view->output);
    }
    if (!view->override_redirect) {
        impl->focus_view(view, true);
    }
    impl->notify_state();
    (void)data;
}

void CompositorImpl::handle_x11_unmap(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, x_unmap);
    view->impl->unmap_view(view);
    (void)data;
}

void CompositorImpl::handle_x11_destroy(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, destroy);
    CompositorImpl* impl = view->impl;
    wl_list_remove(&view->associate.link);
    wl_list_remove(&view->dissociate.link);
    if (view->group) {
        wl_list_remove(&view->x_map.link);
        wl_list_remove(&view->x_unmap.link);
    }
    wl_list_remove(&view->destroy.link);
    wl_list_remove(&view->request_configure.link);
    wl_list_remove(&view->request_activate.link);
    impl->remove_view_from_workspace(view);
    impl->destroy_foreign_toplevel(view);
    if (view->group) {
        wlr_scene_node_destroy(&view->group->node);
        view->group = nullptr;
    }
    Output* output = view->output;
    impl->views.erase(
        std::remove_if(impl->views.begin(), impl->views.end(),
                       [view](const std::unique_ptr<View>& candidate) {
                           return candidate.get() == view;
                       }),
        impl->views.end());
    if (output) {
        impl->retile(output);
    }
    impl->notify_state();
    (void)data;
}

void CompositorImpl::handle_x11_request_configure(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, request_configure);
    auto* event = static_cast<wlr_xwayland_surface_configure_event*>(data);
    if (view->floating || view->override_redirect) {
        wlr_xwayland_surface_configure(view->x11, event->x, event->y, event->width,
                                       event->height);
        view->target = wlr_box{event->x, event->y, event->width, event->height};
        wlr_scene_node_set_position(&view->group->node, event->x, event->y);
        view->impl->update_border(view);
    }
}

void CompositorImpl::handle_x11_request_activate(wl_listener* listener, void* data) {
    View* view = wl_container_of(listener, view, request_activate);
    view->impl->focus_view(view, true);
    (void)data;
}

// ---------------------------------------------------------------------------
// Animation
// ---------------------------------------------------------------------------

int CompositorImpl::handle_animation_timer(void* data) {
    auto* impl = static_cast<CompositorImpl*>(data);
    if (!impl) {
        return 0;
    }
    const int duration = std::max(impl->config().animations.duration, 1);
    bool any = false;
    for (auto& view : impl->views) {
        if (!view->animating) {
            continue;
        }
        double progress = static_cast<double>(now_ms() - view->anim_start_ms) /
                          static_cast<double>(duration);
        progress = std::clamp(progress, 0.0, 1.0);
        double eased = 1.0 - std::pow(1.0 - progress, 3.0);
        int x = static_cast<int>(std::lround(
            view->anim_from_x + (view->target.x - view->anim_from_x) * eased));
        int y = static_cast<int>(std::lround(
            view->anim_from_y + (view->target.y - view->anim_from_y) * eased));
        wlr_scene_node_set_position(&view->group->node, x, y);
        if (progress >= 1.0) {
            view->animating = false;
        } else {
            any = true;
        }
    }
    if (any) {
        wl_event_source_timer_update(impl->animation_timer, 16);
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Public compositor API
// ---------------------------------------------------------------------------

void CompositorImpl::terminate() {
    if (display) {
        wl_display_terminate(display);
    }
}

std::string CompositorImpl::state_json() const {
    Json::Value root;
    root["type"] = "state";
    root["compositor"] = "silenwm";
    root["version"] = "0.2.0";
    root["config_valid"] = config().valid;

    Json::Value outputs_json(Json::arrayValue);
    for (const auto& output : outputs) {
        if (!output->wlr_output) {
            continue;
        }
        Json::Value item;
        item["name"] = output->name;
        item["width"] = output->usable.width;
        item["height"] = output->usable.height;
        item["x"] = output->usable.x;
        item["y"] = output->usable.y;
        item["active_workspace"] = output->active_workspace;
        item["focused"] = output.get() == focused_output;
        outputs_json.append(item);
    }
    root["outputs"] = outputs_json;

    Json::Value windows(Json::arrayValue);
    for (const auto& view : views) {
        if (!view->mapped) {
            continue;
        }
        Json::Value item;
        item["id"] = view->id;
        item["title"] = view->title;
        item["app_id"] = view->app_id;
        item["workspace"] = view->workspace;
        item["output"] = view->output ? view->output->name : "";
        item["focused"] = view.get() == focused_view;
        item["floating"] = view->floating;
        item["fullscreen"] = view->fullscreen;
        item["x"] = view->target.x;
        item["y"] = view->target.y;
        item["width"] = view->target.width;
        item["height"] = view->target.height;
        windows.append(item);
    }
    root["windows"] = windows;

    Json::Value workspaces_json(Json::arrayValue);
    for (const auto& output : outputs) {
        for (const auto& workspace : output->workspaces) {
            Json::Value item;
            item["index"] = workspace->index;
            item["output"] = output->name;
            item["active"] = workspace->index == output->active_workspace;
            item["windows"] = static_cast<Json::UInt>(workspace->views.size());
            workspaces_json.append(item);
        }
    }
    root["workspaces"] = workspaces_json;

    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    builder["emitUTF8"] = true;
    return Json::writeString(builder, root);
}

Compositor::Compositor(ConfigManager& config_manager)
    : impl_(std::make_unique<CompositorImpl>(config_manager, *this)) {
    impl_->rebuild_bindings();
}

Compositor::~Compositor() = default;

int Compositor::run() {
    return impl_->run();
}

void Compositor::terminate() {
    impl_->terminate();
}

wl_display* Compositor::display() const {
    return impl_->display;
}

const Config& Compositor::config() const {
    return impl_->config();
}

ConfigManager& Compositor::config_manager() {
    return impl_->config_manager;
}

bool Compositor::reload_config() {
    return impl_->reload_config();
}

std::string Compositor::state_json() const {
    return impl_->state_json();
}

bool Compositor::focus_view(int id) {
    for (auto& view : impl_->views) {
        if (view->id == id && view->mapped) {
            impl_->focus_view(view.get(), true);
            return true;
        }
    }
    return false;
}

bool Compositor::close_view(int id) {
    for (auto& view : impl_->views) {
        if (view->id == id && view->mapped) {
            impl_->close_view(view.get());
            return true;
        }
    }
    return false;
}

bool Compositor::toggle_floating(int id) {
    for (auto& view : impl_->views) {
        if (view->id == id && view->mapped && view->output && !view->fullscreen) {
            impl_->toggle_floating(view.get());
            return true;
        }
    }
    return false;
}

bool Compositor::toggle_fullscreen(int id) {
    for (auto& view : impl_->views) {
        if (view->id == id && view->mapped && view->output) {
            impl_->toggle_fullscreen(view.get());
            return true;
        }
    }
    return false;
}

bool Compositor::focus_workspace(int index, const std::string& output_name) {
    Output* output = nullptr;
    if (!output_name.empty()) {
        for (auto& candidate : impl_->outputs) {
            if (candidate->name == output_name) {
                output = candidate.get();
                break;
            }
        }
    }
    if (!output && output_name.empty()) {
        output = impl_->focused_or_first_output();
    }
    if (!output || index < 0 ||
        index >= static_cast<int>(output->workspaces.size())) {
        return false;
    }
    impl_->focus_workspace(output, index);
    return true;
}

bool Compositor::move_view_to_workspace(int id, int index) {
    for (auto& view : impl_->views) {
        if (view->id == id && view->mapped && view->output && index >= 0 &&
            index < static_cast<int>(view->output->workspaces.size())) {
            impl_->move_view_to_workspace(view.get(), index);
            return true;
        }
    }
    return false;
}

bool Compositor::launch(const std::string& command) {
    return impl_->spawn_command(command);
}

void Compositor::quit() {
    impl_->terminate();
}

}  // namespace silenwm
