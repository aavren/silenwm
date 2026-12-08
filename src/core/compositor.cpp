#include "screenshot.hpp"
#include "silenwm/common/logging.hpp"
#include "silenwm/common/settings.hpp"
#include "silenwm/common/terminal.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/core/ipc.hpp"
#include "silenwm/core/tiling.hpp"
#include "silenwm/version.hpp"
#include <fcntl.h>
#include <json/json.h>
#include <spawn.h>
#include <sys/inotify.h>
#include <wayland-server-core.h>
extern "C" {
#include <wlr/backend.h>
#include <wlr/backend/drm.h>
#include <wlr/backend/libinput.h>
#include <wlr/backend/wayland.h>
#include <wlr/render/allocator.h>
#include <wlr/render/gles2.h>
#include <wlr/render/pixman.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_data_control_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_ext_data_control_v1.h>
#include <wlr/types/wlr_ext_image_capture_source_v1.h>
#include <wlr/types/wlr_ext_image_copy_capture_v1.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_idle_inhibit_v1.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_linux_drm_syncobj_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_output_management_v1.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_pointer_constraints_v1.h>
#include <wlr/types/wlr_presentation_time.h>
#include <wlr/types/wlr_primary_selection.h>
#include <wlr/types/wlr_primary_selection_v1.h>
#include <wlr/types/wlr_relative_pointer_v1.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_activation_v1.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_dialog_v1.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/box.h>
#include <wlr/util/edges.h>
#include <wlr/util/log.h>
#include <wlr/util/region.h>
#include <wlr/xwayland/xwayland.h>
}
#include <libinput.h>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <sstream>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <tuple>
#include <unistd.h>
#include <vector>

namespace silenwm {

struct CompositorImpl;

namespace detail {

constexpr int kMinWindowSize = 80;

struct Output;
struct View;
struct Keyboard;
struct LayerSurface;

struct SceneOwner {
  View *view = nullptr;
  LayerSurface *layer = nullptr;
};

struct PointerDevice {
  CompositorImpl *impl;
  wlr_input_device *input;
  libinput_device *handle;
  wl_listener destroy{};
  std::vector<uint32_t> buttons;
};

struct DisplayTrial {
  Output *output;
  wlr_output_mode *previous_mode;
  int x, y;
  bool automatic;
  float scale;
  wl_output_transform transform;
  bool adaptive;
  int64_t deadline;
  MonitorConfig::MonitorRule next;
};

struct Workspace {
  int index = 0;
  std::optional<float> master_ratio;
  std::vector<View *> views;
  View *focused = nullptr;
};

struct Output {
  CompositorImpl *impl = nullptr;
  struct wlr_output *wlr_output = nullptr;
  wlr_scene_output *scene_output = nullptr;
  wlr_output_layout_output *layout_output = nullptr;
  wlr_scene_rect *background = nullptr;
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
  CompositorImpl *impl = nullptr;
  SceneOwner scene_owner{this, nullptr};
  int id = 0;
  ViewKind kind = ViewKind::Xdg;
  wlr_xdg_toplevel *xdg = nullptr;
  wlr_xwayland_surface *x11 = nullptr;
  wlr_scene_tree *group = nullptr;
  wlr_scene_tree *surface_tree = nullptr;
  wlr_scene_rect *border = nullptr;
  bool mapped = false;
  bool floating = false;
  bool fullscreen = false;
  bool dialog = false;
  bool override_redirect = false;
  bool launcher = false;
  bool ignore_auto_focus = false;
  int workspace = 0;
  Output *output = nullptr;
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
  wlr_foreign_toplevel_handle_v1 *foreign = nullptr;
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
  wl_listener set_parent{};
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
  CompositorImpl *impl = nullptr;
  struct wlr_keyboard *wlr_keyboard = nullptr;
  struct xkb_context *xkb_context = nullptr;
  std::array<bool, KEY_CNT> consumed_keys{};
  wl_listener modifiers{};
  wl_listener key{};
  wl_listener destroy{};
};

struct LayerSurface {
  CompositorImpl *impl = nullptr;
  SceneOwner scene_owner{nullptr, this};
  wlr_layer_surface_v1 *surface = nullptr;
  wlr_scene_layer_surface_v1 *scene = nullptr;
  Output *output = nullptr;
  bool mapped = false;
  std::optional<wlr_layer_surface_v1_state> layout_state;
  wl_listener commit{};
  wl_listener destroy{};
  wl_listener new_popup{};
};

struct Popup {
  CompositorImpl *impl = nullptr;
  wlr_xdg_popup *popup = nullptr;
  wl_listener commit{};
  wl_listener destroy{};
};

enum class Action {
  None,
  Spawn,
  Terminal,
  Launcher,
  Switcher,
  Screenshot,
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
  Resize,
  SwitchWorkspace,
  CycleWorkspace,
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

} // namespace detail

using namespace detail;

std::string monitor_identity(const wlr_output *output) {
  if (!output->serial || !*output->serial ||
      std::string_view(output->serial).find_first_not_of("0 ") == std::string_view::npos)
    return {};
  std::ostringstream identity;
  for (const char *field : {output->make, output->model, output->serial}) {
    const std::string_view value = field ? field : "";
    identity << value.size() << ':' << value;
  }
  return identity.str();
}

wlr_output_mode *find_output_mode(wlr_output *output, int width, int height,
                                 int refresh_mhz) {
  auto *preferred = wlr_output_preferred_mode(output);
  wlr_output_mode *mode;
  wlr_output_mode *best = nullptr;
  wl_list_for_each(mode, &output->modes, link) {
    if (mode->width != width || mode->height != height)
      continue;
    if (refresh_mhz > 0) {
      if (mode->refresh == refresh_mhz)
        return mode;
    } else if (mode == preferred) {
      return mode;
    } else if (!best || mode->refresh > best->refresh) {
      best = mode;
    }
  }
  return best;
}

bool commit_safe_output(wlr_output *output) {
  wlr_output_state state;
  wlr_output_state_init(&state);
  wlr_output_state_set_enabled(&state, true);
  wlr_output_state_set_scale(&state, 1);
  wlr_output_state_set_transform(&state, WL_OUTPUT_TRANSFORM_NORMAL);
  if (output->adaptive_sync_supported)
    wlr_output_state_set_adaptive_sync_enabled(&state, false);
  if (auto *preferred = wlr_output_preferred_mode(output))
    wlr_output_state_set_mode(&state, preferred);
  const bool committed = wlr_output_commit_state(output, &state);
  wlr_output_state_finish(&state);
  return committed;
}

static const char *acceleration_profile_name(libinput_config_accel_profile profile) {
  switch (profile) {
  case LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT: return "flat";
  case LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE: return "adaptive";
  default: return "unavailable";
  }
}

static const pixman_region32_t *effective_region(wlr_pointer_constraint_v1 *constraint) {
  // wlroots 0.20.2 leaves the effective region empty on creation if the
  // client supplied a null region. In that case the surface input region applies.
  return pixman_region32_not_empty(&constraint->current.region)
             ? &constraint->region : &constraint->surface->input_region;
}

static int64_t now_ms() {
  timespec ts{};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<int64_t>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

static void color_array(const Color &color, float out[4]) {
  out[0] = color.r;
  out[1] = color.g;
  out[2] = color.b;
  out[3] = color.a;
}

static uint32_t parse_modifier(const std::string &token) {
  if (token == "super" || token == "logo" || token == "meta" ||
      token == "win") {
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
  std::transform(
      value.begin(), value.end(), value.begin(),
      [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return value;
}

static xkb_keysym_t parse_keysym(const std::string &token) {
  const std::string key = lower_copy(token);
  if (key == "return" || key == "enter")
    return XKB_KEY_Return;
  if (key == "space")
    return XKB_KEY_space;
  if (key == "escape" || key == "esc")
    return XKB_KEY_Escape;
  if (key == "tab")
    return XKB_KEY_Tab;
  if (key == "backspace")
    return XKB_KEY_BackSpace;
  if (key == "delete" || key == "del")
    return XKB_KEY_Delete;
  if (key == "home")
    return XKB_KEY_Home;
  if (key == "end")
    return XKB_KEY_End;
  if (key == "pageup")
    return XKB_KEY_Page_Up;
  if (key == "pagedown")
    return XKB_KEY_Page_Down;
  if (key == "left")
    return XKB_KEY_Left;
  if (key == "right")
    return XKB_KEY_Right;
  if (key == "up")
    return XKB_KEY_Up;
  if (key == "down")
    return XKB_KEY_Down;
  return xkb_keysym_from_name(token.c_str(), XKB_KEYSYM_CASE_INSENSITIVE);
}

struct CompositorListener {
  wl_listener listener{};
  CompositorImpl *owner;

  static CompositorImpl *from(wl_listener *listener) {
    CompositorListener *entry = wl_container_of(listener, entry, listener);
    return entry->owner;
  }
};

struct CompositorImpl {
  CompositorImpl(ConfigManager &manager, Compositor &owner_ref)
      : config_manager(manager), owner(&owner_ref) {}
  ~CompositorImpl() { destroy(); }

  ConfigManager &config_manager;
  Compositor *owner = nullptr;
  const Config &config() const { return config_manager.get(); }

  wl_display *display = nullptr;
  wlr_backend *backend = nullptr;
  wlr_renderer *renderer = nullptr;
  wlr_allocator *allocator = nullptr;
  wlr_compositor *compositor = nullptr;
  wlr_output_layout *output_layout = nullptr;
  wlr_scene *scene = nullptr;
  wlr_scene_output_layout *scene_layout = nullptr;
  wlr_relative_pointer_manager_v1 *relative_pointer_manager = nullptr;
  wlr_pointer_constraints_v1 *pointer_constraints = nullptr;
  wlr_pointer_constraint_v1 *pointer_constraint = nullptr;
  wlr_scene_node *constraint_node = nullptr;
  wlr_scene_node *pointer_focus_node = nullptr;
  bool constraint_active = false;
  wlr_scene_tree *background_tree = nullptr;
  wlr_scene_tree *bottom_tree = nullptr;
  wlr_scene_tree *window_tree = nullptr;
  wlr_scene_tree *floating_tree = nullptr;
  wlr_scene_tree *dialog_tree = nullptr;
  wlr_scene_tree *top_tree = nullptr;
  wlr_scene_tree *overlay_tree = nullptr;
  wlr_scene_tree *fullscreen_tree = nullptr;
  wlr_scene_tree *fullscreen_dialog_tree = nullptr;

  wlr_xdg_shell *xdg_shell = nullptr;
  wlr_xdg_decoration_manager_v1 *xdg_decoration_manager = nullptr;
  wlr_layer_shell_v1 *layer_shell = nullptr;
  wlr_seat *seat = nullptr;
  wlr_cursor *cursor = nullptr;
  wlr_xcursor_manager *cursor_mgr = nullptr;
  std::string cursor_theme;
  int cursor_size = 0;
  bool client_cursor = false;
  wlr_xwayland *xwayland = nullptr;
  wlr_screencopy_manager_v1 *screencopy_manager = nullptr;
  bool image_copy_capture = false;
  wlr_foreign_toplevel_manager_v1 *foreign_manager = nullptr;
  wlr_output_manager_v1 *output_manager = nullptr;
  wlr_xdg_output_manager_v1 *xdg_output_manager = nullptr;
  wlr_idle_notifier_v1 *idle_notifier = nullptr;
  wlr_idle_inhibit_manager_v1 *idle_inhibit = nullptr;
  wlr_fractional_scale_manager_v1 *fractional_scale_manager = nullptr;
  wlr_session_lock_manager_v1 *session_lock_manager = nullptr;
  wlr_xdg_activation_v1 *xdg_activation = nullptr;
  std::unique_ptr<IpcServer> ipc;
  std::unique_ptr<ClipboardImages> image_clipboard;
  wlr_scene_tree *capture_overlay = nullptr;
  std::array<wlr_scene_rect *, 8> capture_rects{};
  std::optional<std::pair<int, int>> capture_origin;
  bool discard_capture_release = false;
  int64_t screenshot_serial = 0;
  std::string socket_name;

  std::vector<std::unique_ptr<Output>> outputs;
  std::vector<std::unique_ptr<View>> views;
  std::vector<std::unique_ptr<Keyboard>> keyboards;
  std::vector<std::unique_ptr<PointerDevice>> pointers;
  std::optional<DisplayTrial> display_trial;
  wl_event_source *display_timer = nullptr;
  wl_event_source *identify_timer = nullptr;
  bool identifying_outputs = false;
  std::vector<std::unique_ptr<LayerSurface>> layer_surfaces;
  std::vector<std::unique_ptr<Popup>> popups;
  std::vector<Binding> bindings;
  Json::Value active_settings;

  View *focused_view = nullptr;
  LayerSurface *focused_layer = nullptr;
  Output *focused_output = nullptr;
  int next_view_id = 1;

  CompositorListener backend_new_output{{}, this};
  CompositorListener backend_new_input{{}, this};
  CompositorListener new_xdg_toplevel{{}, this};
  CompositorListener new_xdg_popup{{}, this};
  CompositorListener new_layer_surface{{}, this};
  wl_listener decoration_new_toplevel{};
  CompositorListener seat_request_cursor{{}, this};
  CompositorListener seat_request_selection{{}, this};
  CompositorListener seat_request_primary_selection{{}, this};
  CompositorListener cursor_motion{{}, this};
  CompositorListener cursor_motion_absolute{{}, this};
  CompositorListener cursor_button{{}, this};
  CompositorListener cursor_axis{{}, this};
  CompositorListener cursor_frame{{}, this};
  CompositorListener new_constraint{{}, this};
  CompositorListener constraint_region{{}, this};
  CompositorListener constraint_destroy{{}, this};
  CompositorListener constraint_node_destroy{{}, this};
  CompositorListener pointer_focus_change{{}, this};
  CompositorListener pointer_focus_node_destroy{{}, this};
  CompositorListener keyboard_focus_change{{}, this};
  CompositorListener xwayland_new_surface{{}, this};

  CursorMode cursor_mode = CursorMode::Passthrough;
  View *grabbed_view = nullptr;
  double grab_x = 0;
  double grab_y = 0;
  wlr_box grab_geobox{};
  uint32_t resize_edges = 0;
  uint32_t compositor_grab_button = 0;

  wl_event_source *animation_timer = nullptr;
  wl_event_source *config_source = nullptr;
  wl_event_source *config_timer = nullptr;
  int config_watch = -1;
  std::string config_filename;
  int64_t recording_until = 0;
  wl_event_source *child_timer = nullptr;
  wl_event_source *child_signal = nullptr;
  wl_event_source *interrupt_source = nullptr;
  wl_event_source *terminate_source = nullptr;
  sigset_t original_signal_mask{};
  bool have_original_signal_mask = false;
  std::vector<pid_t> children;
  pid_t panel_pid = -1;
  pid_t environment_pid = -1;
  pid_t launcher_pid = -1;
  pid_t switcher_pid = -1;
  int launcher_previous_focus = 0;
  bool managed_session = false;
  void start_shell();

  bool init(bool listen = true);
  int run();
  void destroy();
  void terminate();
  bool reload_config();
  bool open_launcher();
  bool open_terminal();
  bool open_switcher();
  bool screenshot(std::string_view mode, std::string &error);
  bool capture_image(CaptureBox area, std::string &error);
  void update_capture_overlay();
  void cancel_capture();
  bool apply_configuration();
  void apply_pointer_config(PointerDevice &pointer);
  bool touchpad_disable_safe() const;
  void update_cursor_theme();
  const WindowRule *matching_rule(View *view) const;
  Output *rule_output(const WindowRule *rule, Output *fallback);
  void place_floating(View *view, const WindowRule *rule, const wlr_box &anchor,
                      wlr_box preferred);
  View *transient_parent(const View *view);
  void position_view_layer(View *view);
  void restack_transients(View *parent, size_t depth = 0);
  static void handle_view_set_parent(wl_listener *listener, void *data);
  bool try_display(const Json::Value &request, std::string &error);
  bool finish_display(bool keep, std::string &error);
  bool identify_outputs();
  void watch_configuration();
  void notify_state();
  std::string state_json() const;

  Output *output_from_wlr(wlr_output *wlr_output);
  View *view_from_surface(wlr_surface *surface);
  wlr_surface *surface_at(double lx, double ly, double *sx, double *sy,
                          View **out_view, LayerSurface **out_layer,
                          wlr_scene_node **out_node = nullptr);
  Output *focused_or_first_output();
  Workspace *workspace_for(View *view);
  Workspace *active_workspace(Output *output);

  void arrange_output(Output *output, bool force_retile = true);
  wlr_scene_tree *layer_tree(zwlr_layer_shell_v1_layer layer) const;
  bool exclusive_layer_focused() const;
  void restore_layer_focus();
  void arrange_all();
  void retile(Output *output);
  void apply_geometry(View *view, const wlr_box &box, bool animate);
  void update_border(View *view);
  void update_borders();
  void update_visibility(Output *output);
  void focus_view(View *view, bool raise = true);
  void focus_workspace(Output *output, int index);
  void focus_next(Output *output, int direction);
  View *directional_neighbor(Output *output, Direction direction,
                             bool tiled_only);
  void move_focused(Output *output, Direction direction);
  void resize_focused(Direction direction);
  void move_view_to_workspace(View *view, int index);
  void toggle_floating(View *view);
  void toggle_fullscreen(View *view);
  void close_view(View *view);
  void begin_interactive(View *view, CursorMode mode, uint32_t edges);
  void reset_cursor_mode();

  void add_view_to_workspace(View *view, Output *output, int workspace);
  void remove_view_from_workspace(View *view);
  void update_foreign_toplevel(View *view);
  void destroy_foreign_toplevel(View *view);

  void rebuild_bindings();
  const Binding *find_keybinding(uint32_t mods, xkb_keysym_t sym) const;
  void execute_action(const Binding &binding);
  void apply_keyboard_config(Keyboard *keyboard);
  void process_key(Keyboard &keyboard, const wlr_keyboard_key_event &event);
  void enter_keyboard(wlr_surface *surface);
  void process_cursor_motion(uint32_t time_msec);
  void note_input_activity();
  void track_constraint(wlr_surface *surface, wlr_scene_node *node);
  void track_pointer_focus(wlr_scene_node *node);
  void clear_constraint(bool restore_hint = false, bool destroyed = false);
  void update_constraint();
  bool constrain_motion(double &dx, double &dy);
  void process_cursor_button(uint32_t time_msec, uint32_t button,
                             uint32_t state);
  pid_t spawn_command(const std::string &command, bool executable = false,
                      const char *argument = nullptr);

  void add_output(wlr_output *wlr_output);
  void add_input(wlr_input_device *device);
  void add_popup(wlr_xdg_popup *popup, wlr_scene_tree *parent);
  void setup_x11_view(View *view);
  void unmap_view(View *view);

  static void handle_new_output(wl_listener *listener, void *data);
  static void handle_output_destroy(wl_listener *listener, void *data);
  static void handle_output_frame(wl_listener *listener, void *data);
  static void handle_output_request_state(wl_listener *listener, void *data);
  static void handle_new_input(wl_listener *listener, void *data);
  static void handle_keyboard_modifiers(wl_listener *listener, void *data);
  static void handle_keyboard_key(wl_listener *listener, void *data);
  static void handle_keyboard_destroy(wl_listener *listener, void *data);
  static void handle_cursor_motion(wl_listener *listener, void *data);
  static void handle_cursor_motion_absolute(wl_listener *listener, void *data);
  static void handle_cursor_button(wl_listener *listener, void *data);
  static void handle_cursor_axis(wl_listener *listener, void *data);
  static void handle_cursor_frame(wl_listener *listener, void *data);
  static void handle_seat_request_cursor(wl_listener *listener, void *data);
  static void handle_seat_request_selection(wl_listener *listener, void *data);
  static void handle_seat_request_primary_selection(wl_listener *listener,
                                                    void *data);
  static void handle_new_xdg_toplevel(wl_listener *listener, void *data);
  static void handle_new_xdg_popup(wl_listener *listener, void *data);
  static void handle_new_decoration(wl_listener *listener, void *data);
  static void handle_new_layer_surface(wl_listener *listener, void *data);
  static void handle_new_layer_popup(wl_listener *listener, void *data);
  static void handle_layer_commit(wl_listener *listener, void *data);
  static void handle_layer_destroy(wl_listener *listener, void *data);
  static void handle_xdg_map(wl_listener *listener, void *data);
  static void handle_xdg_unmap(wl_listener *listener, void *data);
  static void handle_xdg_commit(wl_listener *listener, void *data);
  static void handle_xdg_destroy(wl_listener *listener, void *data);
  static void handle_xdg_request_move(wl_listener *listener, void *data);
  static void handle_xdg_request_resize(wl_listener *listener, void *data);
  static void handle_xdg_request_fullscreen(wl_listener *listener, void *data);
  static void handle_xdg_request_maximize(wl_listener *listener, void *data);
  static void handle_xdg_set_title(wl_listener *listener, void *data);
  static void handle_xdg_set_app_id(wl_listener *listener, void *data);
  static void handle_xdg_associate(wl_listener *listener, void *data);
  static void handle_xdg_dissociate(wl_listener *listener, void *data);
  static void handle_x11_associate(wl_listener *listener, void *data);
  static void handle_x11_dissociate(wl_listener *listener, void *data);
  static void handle_x11_map(wl_listener *listener, void *data);
  static void handle_x11_unmap(wl_listener *listener, void *data);
  static void handle_x11_destroy(wl_listener *listener, void *data);
  static void handle_x11_request_configure(wl_listener *listener, void *data);
  static void handle_x11_request_activate(wl_listener *listener, void *data);
  static void handle_x11_request_fullscreen(wl_listener *listener, void *data);
  static void handle_x11_set_title(wl_listener *listener, void *data);
  static void handle_x11_set_class(wl_listener *listener, void *data);
  void update_x11_metadata(View *view);
  static void handle_xwayland_surface(wl_listener *listener, void *data);
  static void handle_popup_commit(wl_listener *listener, void *data);
  static void handle_popup_destroy(wl_listener *listener, void *data);
  static int handle_animation_timer(void *data);
  static int reap_children(int, void *data);
};

static bool parse_binding(const std::string &spec, Binding *out) {
  if (!out || spec.empty()) {
    return false;
  }
  out->mods = 0;
  out->sym = XKB_KEY_NoSymbol;
  size_t start = 0;
  while (start <= spec.size()) {
    size_t plus = spec.find('+', start);
    std::string token = spec.substr(
        start, plus == std::string::npos ? std::string::npos : plus - start);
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

Output *CompositorImpl::output_from_wlr(wlr_output *wlr_output) {
  for (auto &output : outputs) {
    if (output->wlr_output == wlr_output) {
      return output.get();
    }
  }
  return nullptr;
}

Output *CompositorImpl::focused_or_first_output() {
  if (focused_output && !outputs.empty()) {
    return focused_output;
  }
  if (!outputs.empty()) {
    return outputs.front().get();
  }
  return nullptr;
}

Workspace *CompositorImpl::active_workspace(Output *output) {
  if (!output || output->workspaces.empty()) {
    return nullptr;
  }
  return output->workspaces[static_cast<size_t>(output->active_workspace)]
      .get();
}

Workspace *CompositorImpl::workspace_for(View *view) {
  if (!view || !view->output || view->output->workspaces.empty()) {
    return nullptr;
  }
  if (view->workspace < 0 ||
      view->workspace >= static_cast<int>(view->output->workspaces.size())) {
    return nullptr;
  }
  return view->output->workspaces[static_cast<size_t>(view->workspace)].get();
}

View *CompositorImpl::view_from_surface(wlr_surface *surface) {
  for (auto &view : views) {
    if (view->kind == ViewKind::Xdg && view->xdg &&
        view->xdg->base->surface == surface) {
      return view.get();
    }
    if (view->kind == ViewKind::X11 && view->x11 &&
        view->x11->surface == surface) {
      return view.get();
    }
  }
  return nullptr;
}

wlr_surface *CompositorImpl::surface_at(double lx, double ly, double *sx,
                                        double *sy, View **out_view,
                                        LayerSurface **out_layer,
                                        wlr_scene_node **out_node) {
  if (out_view) {
    *out_view = nullptr;
  }
  if (out_layer) {
    *out_layer = nullptr;
  }
  if (out_node)
    *out_node = nullptr;
  wlr_scene_node *node = wlr_scene_node_at(&scene->tree.node, lx, ly, sx, sy);
  if (!node || node->type != WLR_SCENE_NODE_BUFFER) {
    return nullptr;
  }
  wlr_scene_buffer *buffer = wlr_scene_buffer_from_node(node);
  wlr_scene_surface *scene_surface = wlr_scene_surface_try_from_buffer(buffer);
  if (!scene_surface) {
    return nullptr;
  }
  wlr_surface *surface = scene_surface->surface;
  if (out_node)
    *out_node = node;
  if (!out_view && !out_layer)
    return surface;

  wlr_scene_tree *tree = node->parent;
  while (tree && !tree->node.data) {
    tree = tree->node.parent;
  }
  if (tree) {
    const auto *owner = static_cast<SceneOwner *>(tree->node.data);
    if (out_view)
      *out_view = owner->view;
    if (out_layer)
      *out_layer = owner->layer;
  }
  return surface;
}

void CompositorImpl::update_border(View *view) {
  if (!view || !view->border) {
    return;
  }
  const auto &appearance = config().appearance;
  int width = view == focused_view ? appearance.border_width
                                   : appearance.inactive_border_width;
  if (!view->floating)
    width = std::min(width, view->tiled_border);
  if (!view->mapped || width <= 0 || view->fullscreen || view->launcher ||
      view->override_redirect) {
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
  for (auto &view : views) {
    update_border(view.get());
  }
}

void CompositorImpl::apply_geometry(View *view, const wlr_box &box,
                                    bool animate) {
  if (!view || !view->group) {
    return;
  }
  wlr_box target = box;
  target.width = std::max(target.width, 1);
  target.height = std::max(target.height, 1);
  const auto previous = view->target;
  view->target = target;

  if (view->kind == ViewKind::Xdg && view->xdg) {
    constexpr uint32_t all_edges =
        WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT;
    const auto tiled = view->floating || view->fullscreen ? 0 : all_edges;
    if (view->xdg->scheduled.tiled != tiled)
      wlr_xdg_toplevel_set_tiled(view->xdg, tiled);
    if (view->xdg->scheduled.width != target.width ||
        view->xdg->scheduled.height != target.height)
      wlr_xdg_toplevel_set_size(view->xdg, target.width, target.height);
  } else if (view->kind == ViewKind::X11 && view->x11 &&
             (previous.x != target.x || previous.y != target.y ||
              previous.width != target.width ||
              previous.height != target.height)) {
    wlr_xwayland_surface_configure(view->x11, static_cast<int16_t>(target.x),
                                   static_cast<int16_t>(target.y),
                                   static_cast<uint16_t>(target.width),
                                   static_cast<uint16_t>(target.height));
  }
  update_border(view);

  const bool animations = animate && config().animations.enabled &&
                          config().animations.duration > 0 && view->mapped &&
                          !view->fullscreen;
  if (animations && view->animating && previous.x == target.x &&
      previous.y == target.y)
    return;
  const bool should_animate = animations && (view->group->node.x != target.x ||
                                             view->group->node.y != target.y);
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

wlr_scene_tree *
CompositorImpl::layer_tree(zwlr_layer_shell_v1_layer layer) const {
  switch (layer) {
  case ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND:
    return background_tree;
  case ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM:
    return bottom_tree;
  case ZWLR_LAYER_SHELL_V1_LAYER_TOP:
    return top_tree;
  case ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY:
    return overlay_tree;
  }
  return top_tree;
}

void CompositorImpl::arrange_output(Output *output, bool force_retile) {
  if (!output || !output->wlr_output)
    return;

  wlr_box full{};
  wlr_output_layout_get_box(output_layout, output->wlr_output, &full);
  wlr_box usable = full;

  // Place mapped exclusive surfaces first. Initial configures can determine a
  // surface's size, but a client without a buffer must not reserve space.
  static constexpr std::array layers = {
      ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY,
      ZWLR_LAYER_SHELL_V1_LAYER_TOP,
      ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM,
      ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND,
  };
  for (bool exclusive : {true, false}) {
    for (auto kind : layers) {
      for (const auto &layer : layer_surfaces) {
        auto *surface = layer->surface;
        if (layer->output != output || !surface->initialized ||
            surface->current.layer != kind)
          continue;
        const bool reserves =
            surface->surface->mapped && surface->current.exclusive_zone > 0;
        if (reserves != exclusive)
          continue;
        auto *parent = layer_tree(kind);
        if (layer->scene->tree->node.parent != parent) {
          wlr_scene_node_reparent(&layer->scene->tree->node, parent);
        }
        auto remaining = usable;
        wlr_scene_layer_surface_v1_configure(layer->scene, &full, &remaining);
        if (reserves)
          usable = remaining;
      }
    }
  }

  usable.width = std::max(usable.width, 0);
  usable.height = std::max(usable.height, 0);
  const bool changed = !wlr_box_equal(&output->usable, &usable);
  output->usable = usable;
  if (output->background) {
    float color[4];
    color_array(config().appearance.background, color);
    wlr_scene_rect_set_color(output->background, color);
    wlr_scene_rect_set_size(output->background, full.width, full.height);
    wlr_scene_node_set_position(&output->background->node, full.x, full.y);
  }
  if (changed && usable.width > 0 && usable.height > 0) {
    for (const auto &view : views) {
      if (view->output != output || !view->mapped || !view->floating ||
          view->fullscreen || view->launcher || view->override_redirect)
        continue;
      auto box = view->target;
      box.width = std::clamp(box.width, 1, usable.width);
      box.height = std::clamp(box.height, 1, usable.height);
      box.x = std::clamp(box.x, usable.x, usable.x + usable.width - box.width);
      box.y =
          std::clamp(box.y, usable.y, usable.y + usable.height - box.height);
      if (!wlr_box_equal(&box, &view->target))
        apply_geometry(view.get(), box, false);
    }
  }
  if (changed || force_retile)
    retile(output);
}

void CompositorImpl::arrange_all() {
  for (auto &output : outputs) {
    arrange_output(output.get());
  }
}

void CompositorImpl::retile(Output *output) {
  if (!output) {
    return;
  }
  Workspace *workspace = active_workspace(output);
  if (!workspace) {
    return;
  }
  std::vector<View *> tiled;
  for (View *view : workspace->views) {
    if (view->mapped && !view->floating && !view->fullscreen) {
      tiled.push_back(view);
    }
  }
  const auto [x, y, width, height] = output->usable;
  const auto &layout = config().layout;
  const int count = static_cast<int>(tiled.size());
  for (int i = 0; i < count; ++i) {
    const auto slot =
        tile_box({x, y, width, height}, i, count, layout.mode,
                 workspace->master_ratio.value_or(layout.master_ratio),
                 layout.outer_gap, layout.inner_gap);
    const int border = fitted_border(
        slot, std::max(config().appearance.border_width,
                       config().appearance.inactive_border_width));
    View *view = tiled[static_cast<size_t>(i)];
    view->tiled_border = border;
    apply_geometry(view,
                   {slot.x + border, slot.y + border, slot.width - border * 2,
                    slot.height - border * 2},
                   layout.mode != "monocle");
  }
  if (layout.mode == "monocle" && workspace->focused &&
      !workspace->focused->floating && !workspace->focused->fullscreen) {
    wlr_scene_node_raise_to_top(&workspace->focused->group->node);
  }

  for (View *view : workspace->views) {
    if (view->fullscreen && view->mapped) {
      wlr_box full{};
      wlr_output_layout_get_box(output_layout, output->wlr_output, &full);
      apply_geometry(view, full, false);
    }
  }
  update_borders();
}

void CompositorImpl::update_visibility(Output *output) {
  if (!output) {
    return;
  }
  for (auto &view : views) {
    if (view->output != output) {
      continue;
    }
    bool visible = view->mapped && view->workspace == output->active_workspace;
    if (view->group) {
      wlr_scene_node_set_enabled(&view->group->node, visible);
    }
  }
  int x, y;
  if (pointer_focus_node && !wlr_scene_node_coords(pointer_focus_node, &x, &y))
    wlr_seat_pointer_notify_clear_focus(seat);
}

void CompositorImpl::add_view_to_workspace(View *view, Output *output,
                                           int workspace_index) {
  if (!view || !output) {
    return;
  }
  if (workspace_index < 0 ||
      workspace_index >= static_cast<int>(output->workspaces.size())) {
    workspace_index = 0;
  }
  view->output = output;
  view->workspace = workspace_index;
  Workspace *workspace =
      output->workspaces[static_cast<size_t>(workspace_index)].get();
  if (std::find(workspace->views.begin(), workspace->views.end(), view) ==
      workspace->views.end()) {
    workspace->views.push_back(view);
  }
  if (output->active_workspace == workspace_index) {
    wlr_scene_node_set_enabled(&view->group->node, view->mapped);
  } else {
    wlr_scene_node_set_enabled(&view->group->node, false);
  }
}

void CompositorImpl::remove_view_from_workspace(View *view) {
  Workspace *workspace = workspace_for(view);
  if (workspace) {
    workspace->views.erase(
        std::remove(workspace->views.begin(), workspace->views.end(), view),
        workspace->views.end());
    if (workspace->focused == view) {
      workspace->focused =
          workspace->views.empty() ? nullptr : workspace->views.back();
    }
  }
  if (focused_view == view) {
    focused_view = nullptr;
  }
  if (grabbed_view == view) {
    reset_cursor_mode();
  }
}

void CompositorImpl::focus_view(View *view, bool raise) {
  if (!view || !view->mapped) {
    return;
  }
  // Redirect focus to a modal child in the same workspace before activating its
  // parent.
  for (size_t depth = 0; depth < views.size(); ++depth) {
    const auto modal =
        std::ranges::find_if(views, [this, view](const auto &candidate) {
          if (!candidate->mapped || candidate->output != view->output ||
              candidate->workspace != view->workspace ||
              transient_parent(candidate.get()) != view)
            return false;
          if (candidate->x11)
            return candidate->x11->modal;
          const auto *dialog =
              wlr_xdg_dialog_v1_try_from_wlr_xdg_toplevel(candidate->xdg);
          return dialog && dialog->modal;
        });
    if (modal == views.end())
      break;
    view = modal->get();
  }
  if (view->output && view->workspace != view->output->active_workspace) {
    focus_workspace(view->output, view->workspace);
  }
  View *previous = focused_view;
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
    Workspace *workspace = workspace_for(view);
    if (workspace && !view->launcher) {
      workspace->focused = view;
    }
  }
  if (view->kind == ViewKind::Xdg && view->xdg) {
    wlr_xdg_toplevel_set_activated(view->xdg, true);
  }
  if (view->foreign) {
    wlr_foreign_toplevel_handle_v1_set_activated(view->foreign, true);
  }
  if (raise && view->group) {
    wlr_scene_node_raise_to_top(&view->group->node);
    restack_transients(view);
  }
  if (!exclusive_layer_focused()) {
    focused_layer = nullptr;
    if (view->xdg)
      enter_keyboard(view->xdg->base->surface);
    else if (view->x11)
      enter_keyboard(view->x11->surface);
  }
  if (idle_notifier) {
    wlr_idle_notifier_v1_notify_activity(idle_notifier, seat);
  }
  update_borders();
  notify_state();
}

void CompositorImpl::focus_workspace(Output *output, int index) {
  if (!output || index < 0 ||
      index >= static_cast<int>(output->workspaces.size())) {
    return;
  }
  if (output->active_workspace == index && focused_output == output) {
    return;
  }
  if (pointer_constraint) {
    clear_constraint();
    wlr_seat_pointer_notify_clear_focus(seat);
  }
  output->active_workspace = index;
  focused_output = output;
  update_visibility(output);
  retile(output);
  Workspace *workspace = active_workspace(output);
  View *target = workspace ? workspace->focused : nullptr;
  if (!target || !target->mapped) {
    target = nullptr;
    if (workspace) {
      for (View *view : workspace->views) {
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
      wlr_foreign_toplevel_handle_v1_set_activated(focused_view->foreign,
                                                   false);
    }
    focused_view = nullptr;
    if (!exclusive_layer_focused()) {
      focused_layer = nullptr;
      wlr_seat_keyboard_clear_focus(seat);
    }
  }
  update_borders();
  notify_state();
}

void CompositorImpl::focus_next(Output *output, int direction) {
  Workspace *workspace = active_workspace(output);
  if (!workspace || workspace->views.empty()) {
    return;
  }
  std::vector<View *> candidates;
  for (View *view : workspace->views) {
    if (view->mapped && !view->override_redirect) {
      candidates.push_back(view);
    }
  }
  if (candidates.empty()) {
    return;
  }
  auto it = std::find(candidates.begin(), candidates.end(), focused_view);
  const int count = static_cast<int>(candidates.size());
  const int index =
      it == candidates.end()
          ? (direction < 0 ? count - 1 : 0)
          : (static_cast<int>(it - candidates.begin()) + direction + count) %
                count;
  focus_view(candidates[static_cast<size_t>(index)], true);
}

View *CompositorImpl::directional_neighbor(Output *output, Direction direction,
                                           bool tiled_only) {
  Workspace *workspace = active_workspace(output);
  if (!workspace || !focused_view || workspace_for(focused_view) != workspace ||
      (tiled_only && (focused_view->floating || focused_view->fullscreen))) {
    return nullptr;
  }
  const auto box = [](const View *view) {
    const auto [x, y, width, height] = view->target;
    return TileBox{x, y, width, height};
  };
  const auto origin = box(focused_view);
  View *neighbor = nullptr;
  std::optional<NeighborScore> best;
  for (View *candidate : workspace->views) {
    if (candidate == focused_view || !candidate->mapped ||
        candidate->override_redirect ||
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

void CompositorImpl::move_focused(Output *output, Direction direction) {
  View *neighbor = directional_neighbor(output, direction, true);
  if (!neighbor) {
    return;
  }
  auto &order = active_workspace(output)->views;
  std::iter_swap(std::find(order.begin(), order.end(), focused_view),
                 std::find(order.begin(), order.end(), neighbor));
  retile(output);
  notify_state();
}

void CompositorImpl::resize_focused(Direction direction) {
  auto *view = focused_view;
  if (!view || !view->output || view->fullscreen || !view->mapped)
    return;
  const bool horizontal =
      direction == Direction::Left || direction == Direction::Right;
  const bool increase =
      direction == Direction::Right || direction == Direction::Down;
  if (view->floating) {
    auto box = view->target;
    auto &length = horizontal ? box.width : box.height;
    length = std::clamp(length + (increase ? 24 : -24), kMinWindowSize, 16384);
    apply_geometry(view, box, false);
  } else {
    const auto &layout = config().layout;
    if ((layout.mode != "tiling" && layout.mode != "vertical") ||
        horizontal != (layout.mode == "tiling"))
      return;
    auto *workspace = workspace_for(view);
    if (!workspace)
      return;
    auto tiled = std::views::filter(workspace->views, [](const auto *window) {
      return window->mapped && !window->floating && !window->fullscreen;
    });
    auto first = tiled.begin();
    if (first == tiled.end() || std::ranges::distance(tiled) < 2)
      return;
    const bool grow_master = (*first == view) == increase;
    workspace->master_ratio =
        std::clamp(workspace->master_ratio.value_or(layout.master_ratio) +
                       (grow_master ? 0.04f : -0.04f),
                   .1f, .9f);
    retile(view->output);
  }
  notify_state();
}

void CompositorImpl::move_view_to_workspace(View *view, int index) {
  if (!view || !view->output) {
    return;
  }
  Output *output = view->output;
  if (index < 0 || index >= static_cast<int>(output->workspaces.size())) {
    return;
  }
  if (view->workspace == index) {
    return;
  }
  std::vector<View *> moving{view};
  for (size_t i = 0; i < moving.size(); ++i) {
    for (const auto &item : views) {
      if (item->mapped && item->output == output &&
          item->workspace == view->workspace &&
          transient_parent(item.get()) == moving[i] &&
          !std::ranges::contains(moving, item.get()))
        moving.push_back(item.get());
    }
  }
  const bool was_focused =
      focused_view && std::ranges::contains(moving, focused_view);
  if (was_focused) {
    if (focused_view->xdg) {
      wlr_xdg_toplevel_set_activated(focused_view->xdg, false);
    }
    if (focused_view->foreign) {
      wlr_foreign_toplevel_handle_v1_set_activated(focused_view->foreign,
                                                   false);
    }
    if (!exclusive_layer_focused())
      wlr_seat_keyboard_clear_focus(seat);
  }
  for (auto *member : moving) {
    remove_view_from_workspace(member);
    add_view_to_workspace(member, output, index);
  }
  position_view_layer(view);
  restack_transients(view);
  if (was_focused) {
    focus_next(output, 1);
  }
  retile(output);
  notify_state();
}

void CompositorImpl::toggle_floating(View *view) {
  if (!view || !view->mapped || view->fullscreen || view->dialog ||
      view->launcher || view->override_redirect || !view->output) {
    return;
  }
  if (!view->floating) {
    view->floating = true;
    if (view->xdg) {
      wlr_xdg_toplevel_set_tiled(view->xdg, 0);
    }
    if (config().window_management.center_floating && view->output) {
      const wlr_box area = view->output->usable;
      int width =
          std::max(static_cast<int>(static_cast<float>(area.width) * 0.6f),
                   kMinWindowSize);
      int height =
          std::max(static_cast<int>(static_cast<float>(area.height) * 0.6f),
                   kMinWindowSize);
      wlr_box box{area.x + (area.width - width) / 2,
                  area.y + (area.height - height) / 2, width, height};
      apply_geometry(view, box, true);
    }
  } else {
    view->floating = false;
  }
  position_view_layer(view);
  retile(view->output);
  focus_view(view, true);
  notify_state();
}

void CompositorImpl::toggle_fullscreen(View *view) {
  if (!view || !view->mapped || view->launcher || view->override_redirect ||
      !view->output) {
    return;
  }
  if (!view->fullscreen) {
    if (view->floating) {
      view->float_geometry = view->target;
    }
    view->fullscreen = true;
    position_view_layer(view);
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
    position_view_layer(view);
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
  restack_transients(view);
  notify_state();
}

void CompositorImpl::close_view(View *view) {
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

void CompositorImpl::begin_interactive(View *view, CursorMode mode,
                                       uint32_t edges) {
  if (!view || !view->mapped || !view->floating || view->fullscreen ||
      !cursor) {
    return;
  }
  grabbed_view = view;
  cursor_mode = mode;
  clear_constraint();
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

void CompositorImpl::update_foreign_toplevel(View *view) {
  if (!view || !view->mapped || view->override_redirect || view->launcher) {
    return;
  }
  if (!view->foreign && foreign_manager) {
    view->foreign = wlr_foreign_toplevel_handle_v1_create(foreign_manager);
    if (!view->foreign) {
      return;
    }
    view->foreign->data = view;
    wlr_foreign_toplevel_handle_v1_set_title(view->foreign,
                                             view->title.c_str());
    wlr_foreign_toplevel_handle_v1_set_app_id(view->foreign,
                                              view->app_id.c_str());
    view->foreign_activate.notify = [](wl_listener *listener, void *data) {
      View *view = wl_container_of(listener, view, foreign_activate);
      (void)data;
      if (view && view->impl) {
        view->impl->focus_view(view, true);
      }
    };
    wl_signal_add(&view->foreign->events.request_activate,
                  &view->foreign_activate);
    view->foreign_close.notify = [](wl_listener *listener, void *data) {
      View *view = wl_container_of(listener, view, foreign_close);
      (void)data;
      if (view && view->impl) {
        view->impl->close_view(view);
      }
    };
    wl_signal_add(&view->foreign->events.request_close, &view->foreign_close);
  }
  if (view->foreign) {
    wlr_foreign_toplevel_handle_v1_set_title(view->foreign,
                                             view->title.c_str());
    wlr_foreign_toplevel_handle_v1_set_app_id(view->foreign,
                                              view->app_id.c_str());
    if (view->output) {
      wlr_foreign_toplevel_handle_v1_output_enter(view->foreign,
                                                  view->output->wlr_output);
    }
    wlr_foreign_toplevel_handle_v1_set_fullscreen(view->foreign,
                                                  view->fullscreen);
    wlr_foreign_toplevel_handle_v1_set_activated(view->foreign,
                                                 view == focused_view);
  }
}

void CompositorImpl::destroy_foreign_toplevel(View *view) {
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

bool CompositorImpl::init(bool listen) {
  wlr_log_init(getenv("SILENWM_DEBUG") ? WLR_DEBUG : WLR_ERROR, nullptr);
  active_settings = settings_values(config());

  display = wl_display_create();
  if (!display) {
    log_error("Failed to create Wayland display");
    return false;
  }

  auto *loop = wl_display_get_event_loop(display);
  if (sigprocmask(SIG_SETMASK, nullptr, &original_signal_mask) < 0) {
    log_error("Failed to read the signal mask");
    return false;
  }
  have_original_signal_mask = true;
  sigset_t blocked{};
  sigemptyset(&blocked);
  sigaddset(&blocked, SIGPIPE);
  sigprocmask(SIG_BLOCK, &blocked, nullptr);
  const auto on_signal = [](int, void *data) {
    static_cast<CompositorImpl *>(data)->terminate();
    return 0;
  };
  interrupt_source = wl_event_loop_add_signal(loop, SIGINT, on_signal, this);
  terminate_source = wl_event_loop_add_signal(loop, SIGTERM, on_signal, this);
  child_timer = wl_event_loop_add_timer(
      loop,
      [](void *data) {
        auto *self = static_cast<CompositorImpl *>(data);
        self->panel_pid = self->spawn_command("silen-panel", true);
        if (self->panel_pid < 0)
          wl_event_source_timer_update(self->child_timer, 2000);
        return 0;
      },
      this);
  child_signal = wl_event_loop_add_signal(loop, SIGCHLD, reap_children, this);
  identify_timer = wl_event_loop_add_timer(
      loop,
      [](void *data) {
        auto *self = static_cast<CompositorImpl *>(data);
        self->identifying_outputs = false;
        self->notify_state();
        return 0;
      },
      this);
  display_timer = wl_event_loop_add_timer(
      loop,
      [](void *data) {
        std::string message;
        auto *self = static_cast<CompositorImpl *>(data);
        if (!self->finish_display(false, message))
          log_warn("Display rollback: {}", message);
        return 0;
      },
      this);
  if (!interrupt_source || !terminate_source || !child_timer || !child_signal ||
      !display_timer) {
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
  if (!wlr_renderer_init_wl_shm(renderer, display)) {
    log_error("Failed to initialize Wayland shared-memory buffers");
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
  wlr_ext_data_control_manager_v1_create(display, 1);
  wlr_xdg_activation_v1_create(display);
  wlr_xdg_wm_dialog_v1_create(display, 1);
  wlr_viewporter_create(display);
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
  const int drm_fd = wlr_renderer_get_drm_fd(renderer);
  if (drm_fd >= 0 &&
      wlr_renderer_get_texture_formats(renderer, WLR_BUFFER_CAP_DMABUF)) {
    if (auto *dmabuf =
            wlr_linux_dmabuf_v1_create_with_renderer(display, 4, renderer))
      wlr_scene_set_linux_dmabuf_v1(scene, dmabuf);
  }
  if (drm_fd >= 0 && backend->features.timeline && renderer->features.timeline)
    wlr_linux_drm_syncobj_manager_v1_create(display, 1, drm_fd);
  wlr_presentation_create(display, backend, 1);

  background_tree = wlr_scene_tree_create(&scene->tree);
  bottom_tree = wlr_scene_tree_create(&scene->tree);
  window_tree = wlr_scene_tree_create(&scene->tree);
  floating_tree = wlr_scene_tree_create(&scene->tree);
  dialog_tree = wlr_scene_tree_create(&scene->tree);
  top_tree = wlr_scene_tree_create(&scene->tree);
  fullscreen_tree = wlr_scene_tree_create(&scene->tree);
  fullscreen_dialog_tree = wlr_scene_tree_create(&scene->tree);
  overlay_tree = wlr_scene_tree_create(&scene->tree);
  if (!scene_layout || !background_tree || !bottom_tree || !window_tree ||
      !floating_tree || !dialog_tree || !top_tree || !overlay_tree ||
      !fullscreen_tree || !fullscreen_dialog_tree) {
    log_error("Failed to create scene layers");
    return false;
  }

  xdg_shell = wlr_xdg_shell_create(display, 5);
  if (!xdg_shell) {
    log_error("Failed to create xdg-shell");
    return false;
  }
  new_xdg_toplevel.listener.notify = handle_new_xdg_toplevel;
  wl_signal_add(&xdg_shell->events.new_toplevel, &new_xdg_toplevel.listener);
  new_xdg_popup.listener.notify = handle_new_xdg_popup;
  wl_signal_add(&xdg_shell->events.new_popup, &new_xdg_popup.listener);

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
  new_layer_surface.listener.notify = handle_new_layer_surface;
  wl_signal_add(&layer_shell->events.new_surface, &new_layer_surface.listener);

  seat = wlr_seat_create(display, "seat0");
  if (!seat) {
    log_error("Failed to create seat");
    return false;
  }
  image_clipboard = std::make_unique<ClipboardImages>(display, seat);
  seat_request_cursor.listener.notify = handle_seat_request_cursor;
  wl_signal_add(&seat->events.request_set_cursor,
                &seat_request_cursor.listener);
  seat_request_selection.listener.notify = handle_seat_request_selection;
  wl_signal_add(&seat->events.request_set_selection,
                &seat_request_selection.listener);
  seat_request_primary_selection.listener.notify =
      handle_seat_request_primary_selection;
  wl_signal_add(&seat->events.request_set_primary_selection,
                &seat_request_primary_selection.listener);
  relative_pointer_manager = wlr_relative_pointer_manager_v1_create(display);
  pointer_constraints = wlr_pointer_constraints_v1_create(display);
  if (!relative_pointer_manager || !pointer_constraints) {
    log_error("Failed to initialize pointer capture protocols");
    return false;
  }
  new_constraint.listener.notify = [](wl_listener *listener, void *data) {
    auto *self = CompositorListener::from(listener);
    auto *constraint = static_cast<wlr_pointer_constraint_v1 *>(data);
    if (constraint->seat != self->seat ||
        constraint->surface != self->seat->pointer_state.focused_surface)
      return;
    double sx, sy;
    wlr_scene_node *node;
    auto *surface = self->surface_at(self->cursor->x, self->cursor->y,
                                    &sx, &sy, nullptr, nullptr, &node);
    if (surface == constraint->surface)
      self->track_constraint(surface, node);
  };
  wl_signal_add(&pointer_constraints->events.new_constraint,
                &new_constraint.listener);
  pointer_focus_change.listener.notify = [](wl_listener *listener, void *) {
    auto *self = CompositorListener::from(listener);
    self->clear_constraint();
    self->track_pointer_focus(nullptr);
    self->client_cursor = false;
    wlr_cursor_set_xcursor(self->cursor, self->cursor_mgr,
                           self->capture_overlay ? "crosshair" : "default");
  };
  wl_signal_add(&seat->pointer_state.events.focus_change,
                &pointer_focus_change.listener);
  keyboard_focus_change.listener.notify = [](wl_listener *listener, void *data) {
    auto *self = CompositorListener::from(listener);
    auto *event = static_cast<wlr_seat_keyboard_focus_change_event *>(data);
    auto *old_x11 = event->old_surface
                        ? wlr_xwayland_surface_try_from_wlr_surface(event->old_surface) : nullptr;
    auto *new_x11 = event->new_surface
                        ? wlr_xwayland_surface_try_from_wlr_surface(event->new_surface) : nullptr;
    if (old_x11 != new_x11) {
      if (old_x11)
        wlr_xwayland_surface_activate(old_x11, false);
      if (new_x11)
        wlr_xwayland_surface_activate(new_x11, true);
    }
    auto *constraint = self->pointer_constraint;
    if (constraint && event->old_surface &&
        wlr_surface_get_root_surface(constraint->surface) ==
            wlr_surface_get_root_surface(event->old_surface) &&
        (!event->new_surface ||
         wlr_surface_get_root_surface(event->new_surface) !=
             wlr_surface_get_root_surface(event->old_surface))) {
      self->clear_constraint();
      wlr_seat_pointer_notify_clear_focus(self->seat);
    }
  };
  wl_signal_add(&seat->keyboard_state.events.focus_change,
                &keyboard_focus_change.listener);

  cursor = wlr_cursor_create();
  if (!cursor) {
    log_error("Failed to create cursor");
    return false;
  }
  wlr_cursor_attach_output_layout(cursor, output_layout);
  update_cursor_theme();
  if (!cursor_mgr) {
    log_error("Failed to create xcursor manager");
    return false;
  }
  cursor_motion.listener.notify = handle_cursor_motion;
  wl_signal_add(&cursor->events.motion, &cursor_motion.listener);
  cursor_motion_absolute.listener.notify = handle_cursor_motion_absolute;
  wl_signal_add(&cursor->events.motion_absolute,
                &cursor_motion_absolute.listener);
  cursor_button.listener.notify = handle_cursor_button;
  wl_signal_add(&cursor->events.button, &cursor_button.listener);
  cursor_axis.listener.notify = handle_cursor_axis;
  wl_signal_add(&cursor->events.axis, &cursor_axis.listener);
  cursor_frame.listener.notify = handle_cursor_frame;
  wl_signal_add(&cursor->events.frame, &cursor_frame.listener);

  backend_new_output.listener.notify = handle_new_output;
  wl_signal_add(&backend->events.new_output, &backend_new_output.listener);
  backend_new_input.listener.notify = handle_new_input;
  wl_signal_add(&backend->events.new_input, &backend_new_input.listener);

  screencopy_manager = wlr_screencopy_manager_v1_create(display);
  image_copy_capture =
      wlr_ext_output_image_capture_source_manager_v1_create(display, 1) &&
      wlr_ext_image_copy_capture_manager_v1_create(display, 1);
  foreign_manager = wlr_foreign_toplevel_manager_v1_create(display);
  output_manager = wlr_output_manager_v1_create(display);
  xdg_output_manager = wlr_xdg_output_manager_v1_create(display, output_layout);
  idle_notifier = wlr_idle_notifier_v1_create(display);
  idle_inhibit = wlr_idle_inhibit_v1_create(display);
  fractional_scale_manager = wlr_fractional_scale_manager_v1_create(display, 1);

  const char *disable_xwayland = getenv("SILENWM_DISABLE_XWAYLAND");
  if (!disable_xwayland || std::string_view(disable_xwayland) != "1") {
    xwayland = wlr_xwayland_create(display, compositor, false);
  }
  if (xwayland) {
    wlr_xwayland_set_seat(xwayland, seat);
    xwayland_new_surface.listener.notify = handle_xwayland_surface;
    wl_signal_add(&xwayland->events.new_surface,
                  &xwayland_new_surface.listener);
  }

  if (listen) {
    const char *socket = wl_display_add_socket_auto(display);
    if (!socket) {
      log_error("Failed to create Wayland socket");
      return false;
    }
    socket_name = socket;
    log_info("Wayland socket: {}", socket_name);

    ipc = std::make_unique<IpcServer>(owner);
    if (!ipc->start())
      log_warn("IPC server failed to start; continuing without IPC");
  }

  animation_timer = wl_event_loop_add_timer(loop, handle_animation_timer, this);
  if (animation_timer) {
    wl_event_source_timer_update(animation_timer, 0);
  }

  if (!wlr_backend_start(backend)) {
    log_error("Failed to start wlroots backend");
    return false;
  }
  if (!listen)
    return true;

  log_info("SilenWM started on WAYLAND_DISPLAY={}", socket_name);
  if (xwayland) {
    log_info("XWayland display: {}", xwayland->display_name);
  }
  managed_session = getenv("SILENWM_MANAGED_SESSION") != nullptr;
  if (managed_session) {
    if (ipc->socket_path().empty())
      return false;
    environment_pid = spawn_command("silen-autostart", true, "--environment");
    if (environment_pid < 0)
      start_shell();
  } else {
    for (const auto &command : config().startup.applications) {
      if (std::ranges::find(config().startup.disabled, command) ==
          config().startup.disabled.end())
        spawn_command(command);
    }
  }
  watch_configuration();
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
  if (managed_session) {
    for (auto pid : children)
      kill(-pid, SIGTERM);
  }
  image_clipboard.reset();
  ipc.reset();
  display_trial.reset();
  for (auto *source : {animation_timer, child_timer, child_signal,
                       interrupt_source, terminate_source, config_source,
                       config_timer, display_timer, identify_timer}) {
    if (source) {
      wl_event_source_remove(source);
    }
  }
  animation_timer = nullptr;
  if (config_watch >= 0)
    close(config_watch);
  clear_constraint();
  track_pointer_focus(nullptr);

  // Destruction emits signals that still reference our view and input objects.
  if (xwayland) {
    wl_list_remove(&xwayland_new_surface.listener.link);
    wlr_xwayland_destroy(xwayland);
    xwayland = nullptr;
  }

  if (display) {
    wl_display_destroy_clients(display);
  }
  for (auto *listener :
       {&backend_new_output.listener, &backend_new_input.listener,
        &cursor_motion.listener, &cursor_motion_absolute.listener,
        &cursor_button.listener, &cursor_axis.listener, &cursor_frame.listener,
        &new_constraint.listener, &pointer_focus_change.listener,
        &keyboard_focus_change.listener,
        &seat_request_cursor.listener, &seat_request_selection.listener,
        &seat_request_primary_selection.listener, &new_xdg_toplevel.listener,
        &new_xdg_popup.listener, &new_layer_surface.listener,
        &decoration_new_toplevel}) {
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
  if (have_original_signal_mask)
    sigprocmask(SIG_SETMASK, &original_signal_mask, nullptr);
}

// ---------------------------------------------------------------------------
// Keybindings
// ---------------------------------------------------------------------------

void CompositorImpl::rebuild_bindings() {
  bindings.clear();
  const auto &keys = config().keybindings;
  auto add = [&](const std::string &spec, Action action, int arg) {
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
  add(keys.switcher, Action::Switcher, 0);
  add(keys.screenshot, Action::Screenshot, 0);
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
  add(keys.resize_left, Action::Resize, static_cast<int>(Direction::Left));
  add(keys.resize_right, Action::Resize, static_cast<int>(Direction::Right));
  add(keys.resize_up, Action::Resize, static_cast<int>(Direction::Up));
  add(keys.resize_down, Action::Resize, static_cast<int>(Direction::Down));
  add(keys.open_settings, Action::Settings, 0);
  add(keys.reload_config, Action::ReloadConfig, 0);
  add(keys.lock_screen, Action::LockScreen, 0);
  add(keys.quit, Action::Quit, 0);
  add(keys.workspace_previous, Action::CycleWorkspace, -1);
  add(keys.workspace_next, Action::CycleWorkspace, 1);

  const std::string *switches[] = {
      &keys.workspace_1, &keys.workspace_2, &keys.workspace_3,
      &keys.workspace_4, &keys.workspace_5, &keys.workspace_6,
      &keys.workspace_7, &keys.workspace_8, &keys.workspace_9,
  };
  const std::string *moves[] = {
      &keys.move_to_workspace_1, &keys.move_to_workspace_2,
      &keys.move_to_workspace_3, &keys.move_to_workspace_4,
      &keys.move_to_workspace_5, &keys.move_to_workspace_6,
      &keys.move_to_workspace_7, &keys.move_to_workspace_8,
      &keys.move_to_workspace_9,
  };
  for (int i = 0; i < 9; ++i) {
    add(*switches[i], Action::SwitchWorkspace, i + 1);
    add(*moves[i], Action::MoveToWorkspace, i + 1);
  }
  for (const auto &[spec, command] : keys.custom) {
    Binding binding{};
    if (!command.empty() && parse_binding(spec, &binding)) {
      binding.action = Action::Spawn;
      binding.command = command;
      bindings.push_back(std::move(binding));
    }
  }
}

const Binding *CompositorImpl::find_keybinding(uint32_t mods,
                                               xkb_keysym_t sym) const {
  const auto normalized = xkb_keysym_to_lower(sym);
  for (const Binding &binding : bindings) {
    if (binding.sym == normalized && binding.mods == mods) {
      return &binding;
    }
  }
  return nullptr;
}

void CompositorImpl::execute_action(const Binding &binding) {
  Output *output = focused_or_first_output();
  View *view = focused_view;
  switch (binding.action) {
  case Action::Spawn:
    spawn_command(binding.command);
    break;
  case Action::Terminal:
    open_terminal();
    break;
  case Action::Launcher:
    open_launcher();
    break;
  case Action::Switcher:
    open_switcher();
    break;
  case Action::Screenshot: {
    std::string error;
    if (!screenshot("region", error))
      log_warn("Screenshot: {}", error);
    break;
  }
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
    const auto direction =
        binding.action == Action::FocusLeft    ? Direction::Left
        : binding.action == Action::FocusRight ? Direction::Right
        : binding.action == Action::FocusUp    ? Direction::Up
                                               : Direction::Down;
    if (config().layout.mode == "monocle") {
      focus_next(
          output,
          direction == Direction::Left || direction == Direction::Up ? -1 : 1);
    } else if (View *neighbor =
                   directional_neighbor(output, direction, false)) {
      focus_view(neighbor, true);
    } else if (config().window_management.focus_wrap) {
      focus_next(
          output,
          direction == Direction::Left || direction == Direction::Up ? -1 : 1);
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
  case Action::Resize:
    resize_focused(static_cast<Direction>(binding.arg));
    break;
  case Action::SwitchWorkspace:
    focus_workspace(output, binding.arg - 1);
    break;
  case Action::CycleWorkspace:
    if (output && !output->workspaces.empty()) {
      const int count = static_cast<int>(output->workspaces.size());
      const int next = output->active_workspace + binding.arg;
      focus_workspace(output, config().workspaces.wrap
                                  ? (next + count) % count
                                  : std::clamp(next, 0, count - 1));
    }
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

void CompositorImpl::watch_configuration() {
  std::error_code error;
  const auto config_path =
      std::filesystem::weakly_canonical(config().config_path, error);
  if (error || config_path.empty())
    return;
  config_filename = config_path.filename().string();
  config_watch = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
  if (config_watch < 0 ||
      inotify_add_watch(config_watch, config_path.parent_path().c_str(),
                        IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE) < 0)
    return;
  auto *loop = wl_display_get_event_loop(display);
  config_timer = wl_event_loop_add_timer(
      loop,
      [](void *data) {
        static_cast<CompositorImpl *>(data)->reload_config();
        return 0;
      },
      this);
  config_source = wl_event_loop_add_fd(
      loop, config_watch, WL_EVENT_READABLE,
      [](int fd, uint32_t, void *data) {
        auto *self = static_cast<CompositorImpl *>(data);
        alignas(inotify_event) char buffer[8192];
        const auto count = read(fd, buffer, sizeof(buffer));
        for (ssize_t offset = 0; offset < count;) {
          const auto *event =
              reinterpret_cast<const inotify_event *>(buffer + offset);
          if (self->config_timer &&
              (event->mask & IN_Q_OVERFLOW ||
               (event->len && self->config_filename == event->name))) {
            wl_event_source_timer_update(self->config_timer, 120);
          }
          offset += sizeof(*event) + event->len;
        }
        return 0;
      },
      this);
}

bool CompositorImpl::apply_configuration() {
  auto next = settings_values(config());
  Json::Value changes(Json::objectValue);
  for (const auto &section : next.getMemberNames()) {
    const auto &previous = active_settings[section];
    for (const auto &key : next[section].getMemberNames()) {
      if (previous[key] != next[section][key])
        changes[section][key] = next[section][key];
    }
  }
  if (changes.empty())
    return false;
  active_settings = std::move(next);

  const auto &appearance = changes["appearance"];
  if (appearance.isMember("cursor_theme") || appearance.isMember("cursor_size"))
    update_cursor_theme();
  if (changes["layout"].isMember("master_ratio"))
    for (auto &output : outputs)
      for (auto &workspace : output->workspaces)
        workspace->master_ratio.reset();
  if (changes.isMember("keybindings"))
    rebuild_bindings();
  if (changes.isMember("keyboard")) {
    for (auto &keyboard : keyboards)
      apply_keyboard_config(keyboard.get());
  }
  if (changes.isMember("mouse")) {
    for (auto &pointer : pointers)
      apply_pointer_config(*pointer);
  }
  if (changes["workspaces"].isMember("count")) {
    const auto count = static_cast<size_t>(config().workspaces.count);
    for (auto &output : outputs) {
      const auto previous = output->workspaces.size();
      if (previous == count)
        continue;
      if (previous > count) {
        auto &destination = *output->workspaces[count - 1];
        for (auto index = count; index < previous; ++index) {
          for (auto *view : output->workspaces[index]->views) {
            view->workspace = destination.index;
            destination.views.push_back(view);
            if (focused_view == view)
              destination.focused = view;
          }
        }
        output->workspaces.resize(count);
        output->active_workspace =
            std::min(output->active_workspace, static_cast<int>(count) - 1);
      } else {
        for (auto index = previous; index < count; ++index) {
          auto workspace = std::make_unique<Workspace>();
          workspace->index = static_cast<int>(index);
          output->workspaces.push_back(std::move(workspace));
        }
      }
      update_visibility(output.get());
    }
  }
  if (changes["animations"].isMember("enabled") ||
      changes["animations"].isMember("duration")) {
    for (auto &view : views) {
      if (!view->animating)
        continue;
      view->animating = false;
      wlr_scene_node_set_position(&view->group->node, view->target.x, view->target.y);
    }
    if (animation_timer)
      wl_event_source_timer_update(animation_timer, 0);
  }
  if (appearance.isMember("border_width") ||
      appearance.isMember("inactive_border_width") ||
      appearance.isMember("background") || !changes["layout"].empty() ||
      changes["workspaces"].isMember("count"))
    arrange_all();
  else if (appearance.isMember("focused_border") ||
           appearance.isMember("unfocused_border"))
    update_borders();
  notify_state();
  return true;
}

bool CompositorImpl::try_display(const Json::Value &request,
                                 std::string &error) {
  if (display_trial) {
    error = "Confirm or revert the current display trial first";
    return false;
  }
  const auto &scale = request["scale"];
  const auto &x = request["x"];
  const auto &y = request["y"];
  const auto &transform = request["transform"];
  if (!request["output"].isString() || !scale.isNumeric() ||
      !std::isfinite(scale.asDouble()) || scale.asDouble() < 0.5 ||
      scale.asDouble() > 4 || !x.isInt() || !y.isInt() || x.asInt() < -32768 ||
      x.asInt() > 32767 || y.asInt() < -32768 || y.asInt() > 32767 ||
      !transform.isInt() || transform.asInt() < 0 || transform.asInt() > 7) {
    error = "Invalid display configuration";
    return false;
  }
  const auto found = std::ranges::find_if(outputs, [&](const auto &candidate) {
    return candidate->name == request["output"].asString();
  });
  if (found == outputs.end()) {
    error = "The output is no longer connected";
    return false;
  }
  auto *output = found->get();
  auto *native = output->wlr_output;
  auto *layout = wlr_output_layout_get(output_layout, native);
  if (!layout) {
    error = "The output is unavailable in the display layout";
    return false;
  }
  auto *selected = native->current_mode;
  if (request.isMember("mode")) {
    const auto &mode = request["mode"];
    if (!mode.isObject() || !mode["width"].isInt() || !mode["height"].isInt() ||
        !mode["refresh_mhz"].isInt()) {
      error = "Invalid display mode";
      return false;
    }
    if (mode["refresh_mhz"].asInt() <= 0) {
      error = "Invalid display refresh rate";
      return false;
    }
    selected = find_output_mode(native, mode["width"].asInt(),
                                mode["height"].asInt(), mode["refresh_mhz"].asInt());
    if (!selected || !native->current_mode) {
      error = "The display mode cannot be tested and restored on this output";
      return false;
    }
  }

  const auto &adaptive = request["adaptive_sync"];
  if (!adaptive.isNull() &&
      (!adaptive.isBool() || !native->adaptive_sync_supported)) {
    error = "Adaptive sync is unavailable on this output";
    return false;
  }
  const bool adaptive_on =
      native->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED;
  auto &trial = display_trial.emplace(DisplayTrial{output,
                                                   native->current_mode,
                                                   layout->x,
                                                   layout->y,
                                                   layout->auto_configured,
                                                   native->scale,
                                                   native->transform,
                                                   adaptive_on,
                                                   now_ms() + 15000,
                                                   {}});
  auto &next = trial.next;
  next.name = output->name;
  next.identity = monitor_identity(native);
  next.scale = scale.asFloat();
  next.x = x.asInt();
  next.y = y.asInt();
  next.transform = transform.asInt();
  if (!adaptive.isNull())
    next.adaptive_sync = adaptive.asBool();
  if (selected) {
    next.width = selected->width;
    next.height = selected->height;
    next.refresh_rate = selected->refresh;
  }
  wlr_output_state state;
  wlr_output_state_init(&state);
  if (selected != native->current_mode)
    wlr_output_state_set_mode(&state, selected);
  wlr_output_state_set_scale(&state, next.scale);
  wlr_output_state_set_transform(
      &state, static_cast<wl_output_transform>(next.transform));
  if (next.adaptive_sync && *next.adaptive_sync != adaptive_on)
    wlr_output_state_set_adaptive_sync_enabled(&state, *next.adaptive_sync);
  const bool success = wlr_output_test_state(native, &state) &&
                       wlr_output_commit_state(native, &state);
  wlr_output_state_finish(&state);
  if (!success) {
    display_trial.reset();
    error = "The output rejected the requested configuration";
    return false;
  }
  if (!wlr_output_layout_add(output_layout, native, next.x, next.y) ||
      wl_event_source_timer_update(display_timer, 15000) < 0) {
    std::string rollback;
    finish_display(false, rollback);
    error = rollback.empty() ? "Could not start the display confirmation" : rollback;
    return false;
  }
  clear_constraint();
  wlr_xcursor_manager_load(cursor_mgr, native->scale);
  wlr_cursor_warp_closest(cursor, nullptr, cursor->x, cursor->y);
  arrange_all();
  notify_state();
  return true;
}

bool CompositorImpl::finish_display(bool keep, std::string &error) {
  if (!display_trial) {
    error = "There is no active display trial";
    return false;
  }
  auto trial = std::move(*display_trial);
  display_trial.reset();
  wl_event_source_timer_update(display_timer, 0);
  if (keep && now_ms() >= trial.deadline) {
    error = "The display confirmation expired";
    keep = false;
  }
  bool saved = false;
  auto *native = trial.output->wlr_output;
  if (keep) {
    auto &next = trial.next;
    next.scale = native->scale;
    next.transform = native->transform;
    if (native->current_mode) {
      next.width = native->current_mode->width;
      next.height = native->current_mode->height;
      next.refresh_rate = native->current_mode->refresh;
    }
    if (native->adaptive_sync_supported)
      next.adaptive_sync =
          native->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED;
    saved = save_monitor_rule(config_manager, trial.next, error);
  }
  if (!saved) {
    wlr_output_state state;
    wlr_output_state_init(&state);
    if (trial.previous_mode && trial.previous_mode != native->current_mode)
      wlr_output_state_set_mode(&state, trial.previous_mode);
    wlr_output_state_set_scale(&state, trial.scale);
    wlr_output_state_set_transform(&state, trial.transform);
    if (native->adaptive_sync_supported &&
        (native->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED) != trial.adaptive)
      wlr_output_state_set_adaptive_sync_enabled(&state, trial.adaptive);
    const bool restored = wlr_output_commit_state(native, &state);
    wlr_output_state_finish(&state);
    if (trial.automatic)
      wlr_output_layout_add_auto(output_layout, native);
    else
      wlr_output_layout_add(output_layout, native, trial.x, trial.y);
    if (!restored) {
      error = commit_safe_output(native)
                  ? "The output rejected rollback and was restored to its preferred configuration"
                  : "The output rejected rollback and its preferred configuration";
    }
    clear_constraint();
    wlr_xcursor_manager_load(cursor_mgr, native->scale);
    wlr_cursor_warp_closest(cursor, nullptr, cursor->x, cursor->y);
    arrange_all();
  }
  if (!saved || !apply_configuration())
    notify_state();
  return error.empty();
}

bool CompositorImpl::identify_outputs() {
  if (!identify_timer || outputs.empty())
    return false;
  identifying_outputs = true;
  wl_event_source_timer_update(identify_timer, 2500);
  notify_state();
  return true;
}

bool CompositorImpl::reload_config() {
  const bool was_valid = config().valid;
  if (!config_manager.reload())
    return false;
  if (!apply_configuration() && was_valid != config().valid)
    notify_state();
  return true;
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

void CompositorImpl::update_cursor_theme() {
  const auto &appearance = config().appearance;
  if (cursor_mgr && appearance.cursor_theme == cursor_theme &&
      appearance.cursor_size == cursor_size)
    return;
  auto *next = wlr_xcursor_manager_create(appearance.cursor_theme.empty()
                                              ? nullptr
                                              : appearance.cursor_theme.c_str(),
                                          appearance.cursor_size);
  if (!next)
    return;
  wlr_xcursor_manager_load(next, 1.0f);
  for (const auto &output : outputs)
    wlr_xcursor_manager_load(next, output->wlr_output->scale);
  auto *previous = cursor_mgr;
  cursor_mgr = next;
  cursor_theme = appearance.cursor_theme;
  cursor_size = appearance.cursor_size;
  if (!client_cursor)
    wlr_cursor_set_xcursor(cursor, cursor_mgr,
                           capture_overlay ? "crosshair" : "default");
  if (previous)
    wlr_xcursor_manager_destroy(previous);
}

const WindowRule *CompositorImpl::matching_rule(View *view) const {
  if (view->override_redirect || view->launcher)
    return nullptr;
  for (const auto &rule : config().window_rules) {
    if (rule.match == "app_id" && view->xdg && view->app_id == rule.pattern)
      return &rule;
    if (rule.match == "class" && view->x11 && view->x11->class_ &&
        rule.pattern == view->x11->class_)
      return &rule;
    if (rule.match == "title" &&
        view->title.find(rule.pattern) != std::string::npos)
      return &rule;
  }
  return nullptr;
}

Output *CompositorImpl::rule_output(const WindowRule *rule, Output *fallback) {
  if (rule && !rule->output.empty()) {
    const auto output = std::ranges::find_if(outputs, [rule](const auto &item) {
      return item->name == rule->output;
    });
    if (output != outputs.end())
      return output->get();
  }
  return fallback ? fallback : focused_or_first_output();
}

View *CompositorImpl::transient_parent(const View *view) {
  if (view->xdg && view->xdg->parent)
    return view_from_surface(view->xdg->parent->base->surface);
  if (view->x11 && view->x11->parent)
    return static_cast<View *>(view->x11->parent->data);
  return nullptr;
}

void CompositorImpl::position_view_layer(View *view) {
  if (!view->group)
    return;
  auto *tree = window_tree;
  if (view->launcher)
    tree = overlay_tree;
  else if (view->fullscreen)
    tree = fullscreen_tree;
  else if (view->dialog || view->override_redirect) {
    tree = dialog_tree;
    auto *child = view;
    for (size_t depth = 0; depth < views.size(); ++depth) {
      auto *parent = transient_parent(child);
      if (!parent || !parent->mapped || parent->output != view->output ||
          parent->workspace != view->workspace)
        break;
      if (parent->launcher || parent->fullscreen) {
        tree = parent->launcher ? overlay_tree : fullscreen_dialog_tree;
        break;
      }
      child = parent;
    }
  } else if (view->floating)
    tree = floating_tree;
  if (view->group->node.parent != tree)
    wlr_scene_node_reparent(&view->group->node, tree);
}

void CompositorImpl::restack_transients(View *parent, size_t depth) {
  if (depth >= views.size())
    return;
  for (const auto &candidate : views) {
    auto *child = candidate.get();
    if (child == parent || !child->mapped || !child->group ||
        transient_parent(child) != parent)
      continue;
    position_view_layer(child);
    wlr_scene_node_raise_to_top(&child->group->node);
    restack_transients(child, depth + 1);
  }
}

void CompositorImpl::handle_view_set_parent(wl_listener *listener, void *) {
  View *view = wl_container_of(listener, view, set_parent);
  auto *impl = view->impl;
  view->dialog =
      view->xdg ? view->xdg->parent != nullptr : view->x11->parent != nullptr;
  if (!view->mapped || view->launcher)
    return;
  view->floating = view->floating || view->dialog;
  impl->position_view_layer(view);
  impl->restack_transients(view);
  if (view->output)
    impl->retile(view->output);
  impl->notify_state();
}

void CompositorImpl::place_floating(View *view, const WindowRule *rule,
                                    const wlr_box &anchor, wlr_box preferred) {
  if (!view->floating || !view->output || view->override_redirect)
    return;
  const auto &area = view->output->usable;
  if (area.width < 1 || area.height < 1)
    return;
  const auto &config = this->config().window_management;
  const auto width = rule && rule->width ? rule->width : config.floating_width;
  const auto height =
      rule && rule->height ? rule->height : config.floating_height;
  preferred.width = std::clamp(width ? width : preferred.width, 1, area.width);
  preferred.height =
      std::clamp(height ? height : preferred.height, 1, area.height);
  if (view->dialog || config.center_floating) {
    preferred.x = anchor.x + (anchor.width - preferred.width) / 2;
    preferred.y = anchor.y + (anchor.height - preferred.height) / 2;
  } else if (view->xdg) {
    // XDG geometry is surface-local. Use a sensible initial layout position.
    preferred.x = area.x + 16;
    preferred.y = area.y + 16;
  }
  if (rule && rule->x)
    preferred.x = *rule->x;
  if (rule && rule->y)
    preferred.y = *rule->y;
  preferred.x =
      std::clamp(preferred.x, area.x, area.x + area.width - preferred.width);
  preferred.y =
      std::clamp(preferred.y, area.y, area.y + area.height - preferred.height);
  apply_geometry(view, preferred, false);
}

void CompositorImpl::apply_keyboard_config(Keyboard *keyboard) {
  if (!keyboard || !keyboard->wlr_keyboard) {
    return;
  }
  xkb_rule_names names{};
  names.rules = config().input.keyboard.rules.c_str();
  names.model = config().input.keyboard.model.c_str();
  names.layout = config().input.keyboard.layout.c_str();
  names.variant = config().input.keyboard.variant.c_str();
  names.options = config().input.keyboard.options.c_str();

  xkb_keymap *keymap = xkb_keymap_new_from_names(keyboard->xkb_context, &names,
                                                 XKB_KEYMAP_COMPILE_NO_FLAGS);
  if (keymap) {
    wlr_keyboard_set_keymap(keyboard->wlr_keyboard, keymap);
    xkb_keymap_unref(keymap);
  } else {
    log_warn("Failed to compile keyboard keymap; using default");
    xkb_keymap *fallback = xkb_keymap_new_from_names(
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

void CompositorImpl::enter_keyboard(wlr_surface *surface) {
  auto *active = wlr_seat_get_keyboard(seat);
  if (!active || !surface) {
    return;
  }
  const auto keyboard = std::find_if(keyboards.begin(), keyboards.end(),
                                     [active](const auto &candidate) {
                                       return candidate->wlr_keyboard == active;
                                     });
  uint32_t keycodes[WLR_KEYBOARD_KEYS_CAP];
  size_t count = 0;
  for (size_t i = 0; i < active->num_keycodes; ++i) {
    const auto key = active->keycodes[i];
    if (keyboard == keyboards.end() || key >= KEY_CNT ||
        !(*keyboard)->consumed_keys[key]) {
      keycodes[count++] = key;
    }
  }
  wlr_seat_keyboard_notify_enter(seat, surface, keycodes, count,
                                 &active->modifiers);
}

void CompositorImpl::process_key(Keyboard &keyboard,
                                 const wlr_keyboard_key_event &event) {
  note_input_activity();
  auto *device = keyboard.wlr_keyboard;
  if (event.keycode >= keyboard.consumed_keys.size()) {
    wlr_seat_keyboard_notify_key(seat, event.time_msec, event.keycode,
                                 event.state);
    return;
  }
  bool &consumed = keyboard.consumed_keys[event.keycode];
  if (consumed) {
    if (event.state == WL_KEYBOARD_KEY_STATE_RELEASED) {
      consumed = false;
    }
    return;
  }
  if (capture_overlay && event.state == WL_KEYBOARD_KEY_STATE_PRESSED) {
    consumed = true;
    if (event.keycode == KEY_ESC)
      cancel_capture();
    return;
  }
  if (focused_view && focused_view->launcher &&
      event.state == WL_KEYBOARD_KEY_STATE_PRESSED &&
      event.keycode == KEY_ESC) {
    consumed = true;
    close_view(focused_view);
    return;
  }
  const bool recording = now_ms() < recording_until && !focused_layer &&
                         focused_view &&
                         focused_view->app_id == "silen-settings";
  if (!recording && event.state == WL_KEYBOARD_KEY_STATE_PRESSED &&
      device->xkb_state && device->keymap) {
    constexpr uint32_t allowed_mods = WLR_MODIFIER_LOGO | WLR_MODIFIER_SHIFT |
                                      WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT;
    const uint32_t mods = wlr_keyboard_get_modifiers(device) & allowed_mods;
    const xkb_keycode_t keycode = event.keycode + 8;
    const auto sym = xkb_state_key_get_one_sym(device->xkb_state, keycode);
    const Binding *binding = find_keybinding(mods, sym);
    if (!binding && (mods & WLR_MODIFIER_SHIFT)) {
      const auto group = xkb_state_key_get_layout(device->xkb_state, keycode);
      const xkb_keysym_t *base_syms = nullptr;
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
  if (!capture_overlay)
    wlr_seat_keyboard_notify_key(seat, event.time_msec, event.keycode,
                                 event.state);
}

void CompositorImpl::note_input_activity() {
  if (idle_notifier)
    wlr_idle_notifier_v1_notify_activity(idle_notifier, seat);
}

void CompositorImpl::track_constraint(wlr_surface *surface,
                                     wlr_scene_node *node) {
  if (!node || capture_overlay || cursor_mode != CursorMode::Passthrough)
    return;
  auto *next = wlr_pointer_constraints_v1_constraint_for_surface(
      pointer_constraints, surface, seat);
  if (next != pointer_constraint) {
    clear_constraint();
    if (next) {
      pointer_constraint = next;
      constraint_node = node;
      constraint_region.listener.notify = [](wl_listener *listener, void *) {
        CompositorListener::from(listener)->update_constraint();
      };
      constraint_destroy.listener.notify = [](wl_listener *listener, void *) {
        CompositorListener::from(listener)->clear_constraint(true, true);
      };
      constraint_node_destroy.listener.notify = [](wl_listener *listener, void *) {
        CompositorListener::from(listener)->clear_constraint();
      };
      wl_signal_add(&next->events.set_region, &constraint_region.listener);
      wl_signal_add(&next->events.destroy, &constraint_destroy.listener);
      wl_signal_add(&node->events.destroy, &constraint_node_destroy.listener);
    }
  }
  update_constraint();
}

void CompositorImpl::track_pointer_focus(wlr_scene_node *node) {
  if (node == pointer_focus_node)
    return;
  if (pointer_focus_node)
    wl_list_remove(&pointer_focus_node_destroy.listener.link);
  pointer_focus_node = node;
  if (node) {
    pointer_focus_node_destroy.listener.notify = [](wl_listener *listener, void *) {
      CompositorListener::from(listener)->track_pointer_focus(nullptr);
    };
    wl_signal_add(&node->events.destroy, &pointer_focus_node_destroy.listener);
  }
}

void CompositorImpl::clear_constraint(bool restore_hint, bool destroyed) {
  if (!pointer_constraint)
    return;
  auto *constraint = pointer_constraint;
  auto *node = constraint_node;
  const bool was_active = constraint_active;
  pointer_constraint = nullptr;
  constraint_node = nullptr;
  constraint_active = false;
  wl_list_remove(&constraint_region.listener.link);
  wl_list_remove(&constraint_destroy.listener.link);
  wl_list_remove(&constraint_node_destroy.listener.link);

  const auto &hint = constraint->current.cursor_hint;
  int x, y;
  if (restore_hint && was_active &&
      constraint->type == WLR_POINTER_CONSTRAINT_V1_LOCKED && hint.enabled &&
      constraint->surface == seat->pointer_state.focused_surface &&
      constraint->surface->mapped && wlr_scene_node_coords(node, &x, &y) &&
      wlr_cursor_warp(cursor, nullptr, x + hint.x, y + hint.y))
    wlr_seat_pointer_warp(seat, hint.x, hint.y);
  // A one-shot constraint may be freed by send_deactivated.
  if (was_active && !destroyed)
    wlr_pointer_constraint_v1_send_deactivated(constraint);
}

void CompositorImpl::update_constraint() {
  if (!pointer_constraint)
    return;
  int lx, ly;
  if (!wlr_scene_node_coords(constraint_node, &lx, &ly)) {
    clear_constraint();
    return;
  }
  const auto *region = effective_region(pointer_constraint);
  const double sx = cursor->x - lx;
  const double sy = cursor->y - ly;
  const bool inside =
      pixman_region32_contains_point(region, std::floor(sx), std::floor(sy), nullptr);
  if (!constraint_active) {
    if (inside) {
      constraint_active = true;
      wlr_pointer_constraint_v1_send_activated(pointer_constraint);
    }
    return;
  }
  if (!pixman_region32_not_empty(region)) {
    clear_constraint();
    return;
  }
  if (inside || pointer_constraint->type == WLR_POINTER_CONSTRAINT_V1_LOCKED)
    return;

  // A confined surface may move or commit a smaller region between motions.
  // Find the closest allowed point that is also on an active output.
  int count;
  const auto *rects = pixman_region32_rectangles(region, &count);
  double best_distance = std::numeric_limits<double>::infinity();
  double best_x = 0, best_y = 0;
  for (const auto &output : outputs) {
    wlr_box box{};
    wlr_output_layout_get_box(output_layout, output->wlr_output, &box);
    for (int i = 0; i < count; ++i) {
      const auto &rect = rects[i];
      const int left = std::max(lx + rect.x1, box.x);
      const int top = std::max(ly + rect.y1, box.y);
      const int right = std::min(lx + rect.x2, box.x + box.width);
      const int bottom = std::min(ly + rect.y2, box.y + box.height);
      if (left >= right || top >= bottom)
        continue;
      const double x = std::clamp(cursor->x, double(left), right - 1.0 / 256);
      const double y = std::clamp(cursor->y, double(top), bottom - 1.0 / 256);
      const double distance = std::hypot(x - cursor->x, y - cursor->y);
      if (distance < best_distance) {
        best_distance = distance;
        best_x = x;
        best_y = y;
      }
    }
  }
  if (std::isfinite(best_distance) &&
      wlr_cursor_warp(cursor, nullptr, best_x, best_y)) {
    wlr_seat_pointer_notify_motion(seat, static_cast<uint32_t>(now_ms()),
                                   best_x - lx, best_y - ly);
    wlr_seat_pointer_notify_frame(seat);
  } else {
    clear_constraint();
  }
}

bool CompositorImpl::constrain_motion(double &dx, double &dy) {
  if (!constraint_active)
    return true;
  if (pointer_constraint->type == WLR_POINTER_CONSTRAINT_V1_LOCKED)
    return false;
  int lx, ly;
  if (!wlr_scene_node_coords(constraint_node, &lx, &ly)) {
    clear_constraint();
    return true;
  }
  const double sx = cursor->x - lx;
  const double sy = cursor->y - ly;
  double x, y;
  if (!wlr_region_confine(effective_region(pointer_constraint), sx, sy, sx + dx, sy + dy,
                          &x, &y))
    return false;
  dx = x - sx;
  dy = y - sy;
  return true;
}

void CompositorImpl::process_cursor_motion(uint32_t time) {
  if (capture_overlay) {
    update_capture_overlay();
    return;
  }
  if (!cursor) {
    return;
  }
  if (cursor_mode == CursorMode::Move && grabbed_view) {
    double x = cursor->x - grab_x;
    double y = cursor->y - grab_y;
    grabbed_view->target.x = static_cast<int>(x);
    grabbed_view->target.y = static_cast<int>(y);
    if (grabbed_view->output) {
      const auto &area = grabbed_view->output->usable;
      auto &box = grabbed_view->target;
      const auto threshold = config().window_management.snap_distance;
      if (std::abs(box.x - area.x) <= threshold)
        box.x = area.x;
      else if (std::abs(box.x + box.width - area.x - area.width) <= threshold)
        box.x = area.x + area.width - box.width;
      if (std::abs(box.y - area.y) <= threshold)
        box.y = area.y;
      else if (std::abs(box.y + box.height - area.y - area.height) <= threshold)
        box.y = area.y + area.height - box.height;
    }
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
      box.height =
          std::max(static_cast<int>(grab_geobox.height - dy), kMinWindowSize);
      box.y += grab_geobox.height - box.height;
    } else if (resize_edges & WLR_EDGE_BOTTOM) {
      box.height =
          std::max(static_cast<int>(grab_geobox.height + dy), kMinWindowSize);
    }
    if (resize_edges & WLR_EDGE_LEFT) {
      box.width =
          std::max(static_cast<int>(grab_geobox.width - dx), kMinWindowSize);
      box.x += grab_geobox.width - box.width;
    } else if (resize_edges & WLR_EDGE_RIGHT) {
      box.width =
          std::max(static_cast<int>(grab_geobox.width + dx), kMinWindowSize);
    }
    apply_geometry(grabbed_view, box, false);
    return;
  }

  update_constraint();
  if (constraint_active) {
    if (pointer_constraint->type == WLR_POINTER_CONSTRAINT_V1_CONFINED) {
      int lx, ly;
      if (wlr_scene_node_coords(constraint_node, &lx, &ly))
        wlr_seat_pointer_notify_motion(seat, time, cursor->x - lx, cursor->y - ly);
    }
    return;
  }
  if (seat->pointer_state.button_count && !wlr_seat_pointer_has_grab(seat)) {
    int lx, ly;
    if (pointer_focus_node && wlr_scene_node_coords(pointer_focus_node, &lx, &ly))
      wlr_seat_pointer_notify_motion(seat, time, cursor->x - lx, cursor->y - ly);
    return;
  }
  double sx = 0;
  double sy = 0;
  View *view = nullptr;
  wlr_scene_node *node = nullptr;
  wlr_surface *surface =
      surface_at(cursor->x, cursor->y, &sx, &sy, &view, nullptr, &node);

  if (view && !exclusive_layer_focused() &&
      !(focused_view && focused_view->launcher) &&
      config().window_management.focus_follows_mouse && view->mapped &&
      !view->override_redirect && !view->ignore_auto_focus &&
      view != focused_view && view->output &&
      view->workspace == view->output->active_workspace) {
    focus_view(view, true);
  }
  if (surface) {
    wlr_seat_pointer_notify_enter(seat, surface, sx, sy);
    if (surface == seat->pointer_state.focused_surface) {
      track_pointer_focus(node);
      track_constraint(surface, node);
    }
    if (!constraint_active ||
        pointer_constraint->type != WLR_POINTER_CONSTRAINT_V1_LOCKED)
      wlr_seat_pointer_notify_motion(seat, time, sx, sy);
  } else {
    wlr_seat_pointer_notify_clear_focus(seat);
  }
}

void CompositorImpl::process_cursor_button(uint32_t time, uint32_t button,
                                           uint32_t state) {
  note_input_activity();
  const bool down = state == WL_POINTER_BUTTON_STATE_PRESSED;
  if (discard_capture_release && button == BTN_LEFT && !down) {
    discard_capture_release = false;
    return;
  }
  if (capture_overlay) {
    if (button != BTN_LEFT)
      return;
    if (down) {
      capture_origin = {static_cast<int>(cursor->x),
                        static_cast<int>(cursor->y)};
      return;
    }
    if (!capture_origin)
      return;
    const auto area = screenshot_region(
        capture_origin->first, capture_origin->second,
        static_cast<int>(cursor->x), static_cast<int>(cursor->y));
    capture_origin.reset();
    cancel_capture();
    std::string error;
    if (area.width > 0 && area.height > 0 && !capture_image(area, error))
      log_warn("Screenshot: {}", error);
    return;
  }
  if (down && !seat->pointer_state.focused_surface && !seat->pointer_state.button_count &&
      cursor_mode == CursorMode::Passthrough)
    process_cursor_motion(time);
  if (!constraint_active && down && !seat->pointer_state.button_count &&
      cursor_mode == CursorMode::Passthrough) {
    double sx = 0;
    double sy = 0;
    View *view = nullptr;
    LayerSurface *layer = nullptr;
    surface_at(cursor->x, cursor->y, &sx, &sy, &view, &layer);
    if (focused_layer && focused_layer != layer) {
      const std::string_view role(focused_layer->surface->namespace_);
      if (role == "silen-menu" || role == "silen-launcher") {
        wlr_layer_surface_v1_destroy(focused_layer->surface);
        view = nullptr;
        layer = nullptr;
        surface_at(cursor->x, cursor->y, &sx, &sy, &view, &layer);
      }
    }
    if (focused_view && focused_view->launcher && view != focused_view)
      close_view(focused_view);
    if (layer && !exclusive_layer_focused() &&
        layer->surface->current.keyboard_interactive ==
            ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND) {
      focused_layer = layer;
      enter_keyboard(layer->surface->surface);
    }
    if (view && !view->override_redirect && !exclusive_layer_focused()) {
      focus_view(view, true);
      auto *keyboard = wlr_seat_get_keyboard(seat);
      const uint32_t mods = keyboard ? wlr_keyboard_get_modifiers(keyboard) : 0;
      if (view->floating && !view->fullscreen && (mods & WLR_MODIFIER_LOGO) &&
          (button == BTN_LEFT || button == BTN_RIGHT)) {
        if (button == BTN_LEFT) {
          begin_interactive(view, CursorMode::Move, 0);
        } else {
          const uint32_t horizontal =
              cursor->x < view->target.x + view->target.width / 2.0
                  ? WLR_EDGE_LEFT
                  : WLR_EDGE_RIGHT;
          const uint32_t vertical =
              cursor->y < view->target.y + view->target.height / 2.0
                  ? WLR_EDGE_TOP
                  : WLR_EDGE_BOTTOM;
          begin_interactive(view, CursorMode::Resize, horizontal | vertical);
        }
        compositor_grab_button = button;
        return;
      }
    }
  }

  if (state == WL_POINTER_BUTTON_STATE_RELEASED &&
      button == compositor_grab_button) {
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
  }
  if (!down && !seat->pointer_state.button_count)
    process_cursor_motion(time);
}

void CompositorImpl::update_capture_overlay() {
  wlr_box bounds{};
  wlr_output_layout_get_box(output_layout, nullptr, &bounds);
  CaptureBox selection{bounds.x, bounds.y, 0, 0};
  if (capture_origin)
    selection = screenshot_region(capture_origin->first, capture_origin->second,
                                  static_cast<int>(cursor->x),
                                  static_cast<int>(cursor->y));
  const auto left = std::clamp(selection.x, bounds.x, bounds.x + bounds.width);
  const auto top = std::clamp(selection.y, bounds.y, bounds.y + bounds.height);
  const auto right =
      std::clamp(selection.x + selection.width, left, bounds.x + bounds.width);
  const auto bottom =
      std::clamp(selection.y + selection.height, top, bounds.y + bounds.height);
  const std::array<CaptureBox, 8> fill{
      {{bounds.x, bounds.y, bounds.width, top - bounds.y},
       {bounds.x, bottom, bounds.width, bounds.y + bounds.height - bottom},
       {bounds.x, top, left - bounds.x, bottom - top},
       {right, top, bounds.x + bounds.width - right, bottom - top},
       {left, top, right - left, bottom > top ? 1 : 0},
       {left, bottom - 1, right - left, bottom > top ? 1 : 0},
       {left, top, right > left ? 1 : 0, bottom - top},
       {right - 1, top, right > left ? 1 : 0, bottom - top}}};
  for (size_t i = 0; i < fill.size(); ++i) {
    const auto &box = fill[i];
    auto *rect = capture_rects[i];
    const bool shown = box.width > 0 && box.height > 0;
    wlr_scene_node_set_enabled(&rect->node, shown);
    if (!shown)
      continue;
    wlr_scene_rect_set_size(rect, box.width, box.height);
    wlr_scene_node_set_position(&rect->node, box.x, box.y);
  }
}

void CompositorImpl::cancel_capture() {
  if (!capture_overlay)
    return;
  wlr_scene_node_destroy(&capture_overlay->node);
  capture_overlay = nullptr;
  discard_capture_release = capture_origin.has_value();
  capture_origin.reset();
  restore_layer_focus();
  wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");
  process_cursor_motion(static_cast<uint32_t>(now_ms()));
  notify_state();
}

bool CompositorImpl::screenshot(std::string_view mode, std::string &error) {
  if (mode == "cancel" || (mode == "region" && capture_overlay)) {
    cancel_capture();
    return true;
  }
  if (capture_overlay) {
    error = "Finish or cancel the current screenshot selection";
    return false;
  }
  if (outputs.empty()) {
    error = "No active outputs";
    return false;
  }
  if (mode == "region") {
    if (cursor_mode != CursorMode::Passthrough || seat->pointer_state.button_count) {
      error = "Release the pointer buttons before selecting a screenshot region";
      return false;
    }
    capture_overlay = wlr_scene_tree_create(overlay_tree);
    if (!capture_overlay) {
      error = "Could not allocate the screenshot overlay";
      return false;
    }
    const float dim[] = {0, 0, 0, .54f};
    const float edge[] = {.66f, .68f, .71f, 1};
    for (size_t i = 0; i < capture_rects.size(); ++i) {
      capture_rects[i] =
          wlr_scene_rect_create(capture_overlay, 1, 1, i < 4 ? dim : edge);
      if (!capture_rects[i]) {
        cancel_capture();
        error = "Could not allocate selection rectangles";
        return false;
      }
    }
    wlr_seat_keyboard_clear_focus(seat);
    wlr_seat_pointer_notify_clear_focus(seat);
    wlr_cursor_set_xcursor(cursor, cursor_mgr, "crosshair");
    update_capture_overlay();
    notify_state();
    return true;
  }
  wlr_box box{};
  if (mode == "monitor")
    wlr_output_layout_get_box(output_layout,
                              focused_or_first_output()->wlr_output, &box);
  else if (mode == "all")
    wlr_output_layout_get_box(output_layout, nullptr, &box);
  else if (mode == "window" && focused_view && !focused_view->launcher)
    box = focused_view->target;
  else {
    error = "Capture mode unavailable or no focused window";
    return false;
  }
  return capture_image({box.x, box.y, box.width, box.height}, error);
}

bool CompositorImpl::capture_image(CaptureBox area, std::string &error) {
  try {
    double density = 1;
    const wlr_box requested{area.x, area.y, area.width, area.height};
    std::vector<std::pair<Output *, wlr_box>> sources;
    for (const auto &output : outputs) {
      wlr_box box{}, intersection{};
      wlr_output_layout_get_box(output_layout, output->wlr_output, &box);
      if (!wlr_box_intersection(&intersection, &requested, &box))
        continue;
      sources.emplace_back(output.get(), box);
      density = std::max<double>(density, output->wlr_output->scale);
    }
    auto dimensions = area;
    // A whole monitor retains its physical dimensions, even when its logical
    // size was rounded.
    if (sources.size() == 1) {
      const auto &[source, box] = sources.front();
      if (wlr_box_equal(&box, &requested)) {
        wlr_output_transformed_resolution(source->wlr_output, &dimensions.width,
                                          &dimensions.height);
        density = 1.;
      }
    }
    auto image = allocate_capture(dimensions, density);
    if (sources.empty() || image.rgb.empty()) {
      error = "Screenshot region is empty or too large";
      return false;
    }
    for (const auto &[output, box] : sources) {
      if (!render_capture(output->scene_output, renderer,
                          {box.x, box.y, box.width, box.height}, area, image)) {
        error = "Could not read pixels from " + output->name;
        return false;
      }
    }
    auto png =
        std::make_shared<const std::vector<std::uint8_t>>(encode_png(image));
    if (png->empty()) {
      error = "Could not encode the screenshot";
      return false;
    }
    const auto &settings = config().screenshots;
    if (settings.clipboard || !settings.save) {
      if (!image_clipboard->copy(png)) {
        error = "Could not own the clipboard selection";
        return false;
      }
    }
    if (settings.save) {
      std::filesystem::path directory(settings.directory);
      if (directory.empty()) {
        const auto *home = getenv("HOME");
        if (!home || home[0] != '/') {
          error = "No screenshot directory available";
          return false;
        }
        directory = std::filesystem::path(home) / "Pictures/Screenshots";
      }
      if (!directory.is_absolute()) {
        error = "Screenshot directory must be absolute";
        return false;
      }
      std::array<char, 240> name{};
      const auto time = std::time(nullptr);
      std::tm local{};
      localtime_r(&time, &local);
      if (!std::strftime(name.data(), name.size(), settings.filename.c_str(),
                         &local) ||
          std::string_view(name.data()).find_first_of("/\\\r\n") !=
              std::string_view::npos) {
        error = "Invalid screenshot filename format";
        return false;
      }
      std::filesystem::create_directories(directory);
      for (int attempt = 0; attempt < 100; ++attempt) {
        const auto suffix = attempt ? "-" + std::to_string(attempt) : "";
        const auto target =
            directory / (std::string(name.data()) + suffix + ".png");
        const int fd =
            open(target.c_str(), O_WRONLY | O_CLOEXEC | O_CREAT | O_EXCL, 0600);
        if (fd < 0 && errno == EEXIST)
          continue;
        if (fd < 0)
          break;
        size_t offset = 0;
        while (offset < png->size()) {
          const auto n = write(fd, png->data() + offset, png->size() - offset);
          if (n < 0 && errno == EINTR)
            continue;
          if (n <= 0)
            break;
          offset += n;
        }
        const bool closed = close(fd) == 0;
        if (closed && offset == png->size()) {
          ++screenshot_serial;
          notify_state();
          return true;
        }
        unlink(target.c_str());
        break;
      }
      error = "Could not save the screenshot in " + directory.string();
      return false;
    }
    ++screenshot_serial;
    notify_state();
    return true;
  } catch (const std::exception &e) {
    error = e.what();
    return false;
  }
}

bool CompositorImpl::open_terminal() {
  const auto start = [this](std::string_view command) {
    const auto executable = terminal_executable(command);
    return !executable.empty() && spawn_command(executable, true) > 0;
  };
  const auto &preference = config().keybindings.terminal_command;
  if (!preference.empty() && preference != "auto") {
    const auto selection = std::ranges::find(terminals, preference,
                                             &TerminalApplication::executable);
    const bool available =
        selection == terminals.end() || !selection->needs_xwayland || xwayland;
    if (available && start(preference))
      return true;
    // Explicit shell commands in existing TOML may contain arguments, quoting
    // or expansions.
    if (preference.find_first_of(" \t\n'\"$|&;<>") != std::string::npos)
      return spawn_command(preference) > 0;
  }
  if (start("xdg-terminal-exec"))
    return true;
  for (const auto &terminal : terminals) {
    if ((!terminal.needs_xwayland || xwayland) &&
        terminal.executable != preference && start(terminal.executable))
      return true;
  }
  log_warn("No installed terminal emulator was found");
  return false;
}

bool CompositorImpl::open_launcher() {
  if (environment_pid > 0)
    return false;
  const auto launcher = std::ranges::find_if(
      views, [](const auto &view) { return view->mapped && view->launcher; });
  if (launcher != views.end()) {
    close_view(launcher->get());
    return true;
  }
  if (launcher_pid > 0)
    return true;
  const auto &command = config().keybindings.launcher_command;
  launcher_pid = spawn_command(command, command == "nocturne-launcher");
  return launcher_pid > 0;
}

bool CompositorImpl::open_switcher() {
  const auto layer =
      std::ranges::find_if(layer_surfaces, [](const auto &surface) {
        return std::string_view(surface->surface->namespace_) ==
               "silen-launcher";
      });
  if (layer != layer_surfaces.end()) {
    wlr_layer_surface_v1_destroy((*layer)->surface);
    return true;
  }
  if (switcher_pid > 0)
    return true;
  switcher_pid = spawn_command("silen-launcher", true);
  return switcher_pid > 0;
}

void CompositorImpl::start_shell() {
  panel_pid = spawn_command("silen-panel", true);
  if (panel_pid < 0)
    wl_event_source_timer_update(child_timer, 2000);
  spawn_command("silen-autostart", true);
}

pid_t CompositorImpl::spawn_command(const std::string &command, bool executable,
                                    const char *argument) {
  if (command.empty()) {
    return -1;
  }
  const char *nested = getenv("SILENWM_NESTED");
  const bool system_session =
      (!nested || std::string_view(nested) != "1") &&
      std::ranges::any_of(outputs, [](const auto &output) {
        return output->wlr_output &&
               wlr_backend_is_drm(output->wlr_output->backend);
      });
  const auto path = config().config_path.string();
  const auto socket = ipc ? ipc->socket_path() : std::string{};
  std::map<std::string, std::string> overrides{
      {"WAYLAND_DISPLAY", socket_name},
      {"WAYLAND_SOCKET", {}},
      {"DISPLAY", xwayland && xwayland->server ? xwayland->display_name : ""},
      {"XDG_CURRENT_DESKTOP", "SilenWM"},
      {"XDG_SESSION_DESKTOP", "SilenWM"},
      {"XDG_SESSION_TYPE", "wayland"},
      {"SILENWM_NESTED", system_session ? "0" : "1"},
      {"SILENWM_CONFIG", path},
      {"SILENWM_SOCKET", socket},
      {"XCURSOR_THEME", config().appearance.cursor_theme},
      {"XCURSOR_SIZE", std::to_string(config().appearance.cursor_size)}};
  if (managed_session)
    overrides["QT_QPA_PLATFORM"] = "wayland";
  if (executable && command == "nocturne-launcher")
    overrides["GDK_BACKEND"] = "wayland";
  if (executable && command == "silen-autostart") {
    Json::StreamWriterBuilder writer;
    writer["indentation"] = "";
    overrides["SILENWM_STARTUP"] =
        Json::writeString(writer, active_settings["startup"]);
  }
  std::vector<std::string> entries;
  for (auto **item = environ; *item; ++item) {
    const std::string_view entry(*item);
    if (!overrides.contains(std::string(entry.substr(0, entry.find('=')))))
      entries.emplace_back(entry);
  }
  for (const auto &[key, value] : overrides) {
    if (!value.empty())
      entries.push_back(key + '=' + value);
  }
  std::vector<char *> environment;
  for (auto &entry : entries)
    environment.push_back(entry.data());
  environment.push_back(nullptr);

  char shell[] = "sh";
  char option[] = "-c";
  char *direct[] = {const_cast<char *>(command.c_str()),
                    const_cast<char *>(argument), nullptr};
  char *wrapped[] = {shell, option, const_cast<char *>(command.c_str()),
                     nullptr};
  posix_spawnattr_t attributes;
  int result = posix_spawnattr_init(&attributes);
  if (result != 0)
    return -1;
  pid_t pid = -1;
  result = posix_spawnattr_setsigmask(&attributes, &original_signal_mask);
  if (result == 0)
    result = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSID |
                                                       POSIX_SPAWN_SETSIGMASK);
  if (result == 0) {
    result = executable ? posix_spawnp(&pid, command.c_str(), nullptr,
                                       &attributes, direct, environment.data())
                        : posix_spawn(&pid, "/bin/sh", nullptr, &attributes,
                                      wrapped, environment.data());
  }
  posix_spawnattr_destroy(&attributes);
  if (result != 0) {
    log_error("Could not start child: {}", strerror(result));
    return -1;
  }
  children.push_back(pid);
  return pid;
}

int CompositorImpl::reap_children(int, void *data) {
  auto *impl = static_cast<CompositorImpl *>(data);
  bool start_shell = false;
  std::erase_if(impl->children, [impl, &start_shell](pid_t pid) {
    int status = 0;
    const auto result = waitpid(pid, &status, WNOHANG);
    if (result != pid && !(result < 0 && errno == ECHILD))
      return false;
    if (pid == impl->environment_pid) {
      impl->environment_pid = -1;
      start_shell = true;
      if (result != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
        log_warn("Desktop activation environment setup failed; portals may be "
                 "unavailable");
    }
    if (pid == impl->launcher_pid)
      impl->launcher_pid = -1;
    if (pid == impl->switcher_pid)
      impl->switcher_pid = -1;
    if (pid == impl->panel_pid) {
      impl->panel_pid = -1;
      wl_event_source_timer_update(impl->child_timer, 2000);
    }
    return true;
  });
  if (start_shell)
    impl->start_shell();
  return 0;
}

// ---------------------------------------------------------------------------
// Static event callbacks
// ---------------------------------------------------------------------------

void CompositorImpl::handle_new_output(wl_listener *listener, void *data) {
  CompositorImpl *impl = CompositorListener::from(listener);
  impl->add_output(static_cast<wlr_output *>(data));
}

void CompositorImpl::add_output(wlr_output *wlr_output) {
  const auto identity = monitor_identity(wlr_output);
  const MonitorConfig::MonitorRule *exact = nullptr, *stable = nullptr, *legacy = nullptr;
  bool ambiguous = false;
  for (const auto &candidate : config().monitors.rules) {
    if (!identity.empty() && candidate.identity == identity) {
      if (candidate.name == wlr_output->name)
        exact = &candidate;
      else if (stable)
        ambiguous = true;
      else
        stable = &candidate;
    } else if (candidate.identity.empty() && candidate.name == wlr_output->name) {
      legacy = &candidate;
    }
  }
  if (stable && std::ranges::any_of(outputs, [&](const auto &output) {
        return output->name == stable->name &&
               monitor_identity(output->wlr_output) == identity;
      }))
    stable = nullptr;
  const auto *rule = exact ? exact : stable && !ambiguous ? stable : legacy;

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
    wlr_output_state_set_transform(
        &state, static_cast<wl_output_transform>(rule->transform));
    if (rule->adaptive_sync && wlr_output->adaptive_sync_supported)
      wlr_output_state_set_adaptive_sync_enabled(&state, *rule->adaptive_sync);
    if (rule->width > 0 && rule->height > 0) {
      if (auto *mode = find_output_mode(wlr_output, rule->width, rule->height,
                                        rule->refresh_rate)) {
        wlr_output_state_set_mode(&state, mode);
      } else if (wl_list_empty(&wlr_output->modes) &&
                 !wlr_output_is_drm(wlr_output)) {
        wlr_output_state_set_custom_mode(&state, rule->width, rule->height,
                                         rule->refresh_rate);
      } else {
        log_warn("Saved mode {}x{} at {} mHz is unavailable on {}; using the preferred mode",
                 rule->width, rule->height, rule->refresh_rate, wlr_output->name);
      }
    }
  }
  if (!(state.committed & WLR_OUTPUT_STATE_MODE)) {
    if (auto *preferred = wlr_output_preferred_mode(wlr_output)) {
      wlr_output_state_set_mode(&state, preferred);
    }
  }
  bool configured = wlr_output_commit_state(wlr_output, &state);
  wlr_output_state_finish(&state);
  if (!configured && rule) {
    configured = commit_safe_output(wlr_output);
    log_warn("Monitor rule rejected for {}; tried the backend defaults",
             wlr_output->name);
  }
  if (!configured) {
    log_warn("Failed to configure output {}", wlr_output->name);
    return;
  }

  auto output = std::make_unique<Output>();
  output->impl = this;
  output->wlr_output = wlr_output;
  output->name = wlr_output->name;
  output->active_workspace = config().workspaces.default_workspace - 1;
  output->scene_output = wlr_scene_output_create(scene, wlr_output);
  if (rule) {
    output->layout_output =
        wlr_output_layout_add(output_layout, wlr_output, rule->x, rule->y);
  } else {
    output->layout_output =
        wlr_output_layout_add_auto(output_layout, wlr_output);
  }
  if (!output->layout_output || !output->scene_output) {
    if (output->layout_output)
      wlr_output_layout_remove(output_layout, wlr_output);
    if (output->scene_output)
      wlr_scene_output_destroy(output->scene_output);
    log_warn("Could not register output {}", wlr_output->name);
    return;
  }
  if (scene_layout) {
    wlr_scene_output_layout_add_output(scene_layout, output->layout_output,
                                       output->scene_output);
  }

  wlr_box full{};
  wlr_output_layout_get_box(output_layout, wlr_output, &full);
  float background[4];
  color_array(config().appearance.background, background);
  output->background = wlr_scene_rect_create(background_tree, full.width,
                                             full.height, background);
  if (output->background) {
    wlr_scene_node_set_position(&output->background->node, full.x, full.y);
    wlr_scene_node_lower_to_bottom(&output->background->node);
  }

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

  wlr_xcursor_manager_load(cursor_mgr, wlr_output->scale);
  Output *raw = output.get();
  outputs.push_back(std::move(output));
  if (!focused_output)
    focused_output = raw;
  for (auto &view : views) {
    if (view->mapped && !view->output) {
      add_view_to_workspace(view.get(), raw, raw->active_workspace);
      update_foreign_toplevel(view.get());
    }
  }
  update_visibility(raw);
  arrange_all();
  if (!focused_view && focused_output == raw)
    focus_next(raw, 1);
  log_info("Output added: {} ({}x{})", raw->name, full.width, full.height);
  notify_state();
}

void CompositorImpl::handle_output_destroy(wl_listener *listener, void *data) {
  Output *output = wl_container_of(listener, output, destroy);
  CompositorImpl *impl = output->impl;
  wlr_output *wlr_out = static_cast<wlr_output *>(data);
  log_info("Output removed: {}", output->name);
  if (impl->display_trial && impl->display_trial->output == output) {
    impl->display_trial.reset();
    wl_event_source_timer_update(impl->display_timer, 0);
  }

  while (true) {
    auto layer = std::find_if(
        impl->layer_surfaces.begin(), impl->layer_surfaces.end(),
        [output](const auto &layer) { return layer->output == output; });
    if (layer == impl->layer_surfaces.end()) {
      break;
    }
    (*layer)->output = nullptr;
    wlr_layer_surface_v1_destroy((*layer)->surface);
  }

  Output *fallback = nullptr;
  for (auto &candidate : impl->outputs) {
    if (candidate.get() != output) {
      fallback = candidate.get();
      break;
    }
  }
  for (auto &view : impl->views) {
    if (view->output == output) {
      view->output = nullptr;
      if (view->launcher) {
        wlr_scene_node_set_enabled(&view->group->node, false);
        impl->close_view(view.get());
        continue;
      }
      if (fallback && view->mapped) {
        impl->add_view_to_workspace(view.get(), fallback,
                                    fallback->active_workspace);
        if (view->floating && !view->fullscreen && view->group) {
          auto box = view->target;
          box.x = fallback->usable.x +
                  std::clamp(box.x - output->usable.x, 0,
                             std::max(0, fallback->usable.width - box.width));
          box.y = fallback->usable.y +
                  std::clamp(box.y - output->usable.y, 0,
                             std::max(0, fallback->usable.height - box.height));
          impl->apply_geometry(view.get(), box, false);
        }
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
                     [output](const std::unique_ptr<Output> &candidate) {
                       return candidate.get() == output;
                     }),
      impl->outputs.end());
  impl->arrange_all();
  if (!impl->focused_view && fallback)
    impl->focus_next(fallback, 1);
  impl->notify_state();
}

void CompositorImpl::handle_output_frame(wl_listener *listener, void *data) {
  Output *output = wl_container_of(listener, output, frame);
  if (!output->scene_output) {
    return;
  }
  wlr_scene_output_commit(output->scene_output, nullptr);
  timespec now{};
  clock_gettime(CLOCK_MONOTONIC, &now);
  wlr_scene_output_send_frame_done(output->scene_output, &now);
  (void)data;
}

void CompositorImpl::handle_output_request_state(wl_listener *listener,
                                                 void *data) {
  Output *output = wl_container_of(listener, output, request_state);
  const auto *event = static_cast<const wlr_output_event_request_state *>(data);
  if (!wlr_output_commit_state(output->wlr_output, event->state)) {
    log_warn("Failed to apply backend state for output {}", output->name);
    return;
  }
  if (event->state->committed & WLR_OUTPUT_STATE_SCALE)
    wlr_xcursor_manager_load(output->impl->cursor_mgr, output->wlr_output->scale);
  output->impl->arrange_all();
  output->impl->notify_state();
}

void CompositorImpl::handle_new_input(wl_listener *listener, void *data) {
  CompositorImpl *impl = CompositorListener::from(listener);
  auto *device = static_cast<wlr_input_device *>(data);
  impl->add_input(device);
}

void CompositorImpl::add_input(wlr_input_device *device) {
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
    wl_signal_add(&keyboard->wlr_keyboard->events.modifiers,
                  &keyboard->modifiers);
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
    auto *handle = wlr_input_device_is_libinput(device)
                       ? wlr_libinput_get_device_handle(device) : nullptr;
    auto pointer = std::make_unique<PointerDevice>(
        PointerDevice{this, device, handle, {}, {}});
    pointer->destroy.notify = [](wl_listener *listener, void *) {
      PointerDevice *pointer = wl_container_of(listener, pointer, destroy);
      auto *impl = pointer->impl;
      auto held = std::move(pointer->buttons);
      const bool libinput = pointer->handle != nullptr;
      wl_list_remove(&pointer->destroy.link);
      std::erase_if(impl->pointers, [pointer](const auto &device) {
        return device.get() == pointer;
      });
      for (uint32_t button : held) {
        if (std::ranges::none_of(impl->pointers, [button](const auto &device) {
              return std::ranges::contains(device->buttons, button);
            }))
          impl->process_cursor_button(static_cast<uint32_t>(now_ms()), button,
                                     WL_POINTER_BUTTON_STATE_RELEASED);
      }
      if (!held.empty())
        wlr_seat_pointer_notify_frame(impl->seat);
      if (libinput) {
        for (auto &remaining : impl->pointers)
          impl->apply_pointer_config(*remaining);
        impl->notify_state();
      }
    };
    wl_signal_add(&device->events.destroy, &pointer->destroy);
    pointers.push_back(std::move(pointer));
    if (handle) {
      for (auto &item : pointers)
        apply_pointer_config(*item);
      notify_state();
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

bool CompositorImpl::touchpad_disable_safe() const {
  return std::ranges::any_of(pointers, [](const auto &device) {
    return device->handle &&
           libinput_device_config_tap_get_finger_count(device->handle) == 0 &&
           libinput_device_config_send_events_get_mode(device->handle) ==
               LIBINPUT_CONFIG_SEND_EVENTS_ENABLED;
  });
}

void CompositorImpl::apply_pointer_config(PointerDevice &pointer) {
  auto *handle = pointer.handle;
  if (!handle)
    return;
  const auto &mouse = config().input.mouse;
  if (libinput_device_config_tap_get_finger_count(handle) > 0) {
    libinput_device_config_tap_set_enabled(
        handle, mouse.tap_to_click ? LIBINPUT_CONFIG_TAP_ENABLED
                                   : LIBINPUT_CONFIG_TAP_DISABLED);
    libinput_device_config_tap_set_drag_enabled(
        handle, mouse.tap_drag ? LIBINPUT_CONFIG_DRAG_ENABLED
                               : LIBINPUT_CONFIG_DRAG_DISABLED);
    if (libinput_device_config_send_events_get_modes(handle) &
        LIBINPUT_CONFIG_SEND_EVENTS_DISABLED)
      libinput_device_config_send_events_set_mode(
          handle, (mouse.touchpad_enabled || !touchpad_disable_safe())
                      ? LIBINPUT_CONFIG_SEND_EVENTS_ENABLED
                      : LIBINPUT_CONFIG_SEND_EVENTS_DISABLED);
  }
  if (libinput_device_config_accel_is_available(handle)) {
    const auto profile =
        mouse.acceleration_profile == "flat"
            ? LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT
        : mouse.acceleration_profile == "adaptive"
            ? LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE
            : libinput_device_config_accel_get_default_profile(handle);
    if (libinput_device_config_accel_get_profiles(handle) & profile) {
      const auto status = libinput_device_config_accel_set_profile(handle, profile);
      if (status != LIBINPUT_CONFIG_STATUS_SUCCESS)
        log_warn("Pointer {} rejected {} acceleration: {}", pointer.input->name,
                 acceleration_profile_name(profile), libinput_config_status_to_str(status));
    }
    libinput_device_config_accel_set_speed(
        handle, std::isfinite(mouse.sensitivity)
                    ? std::clamp(mouse.sensitivity, -1.0, 1.0)
                    : 0.0);
  }
  if (libinput_device_config_scroll_has_natural_scroll(handle))
    libinput_device_config_scroll_set_natural_scroll_enabled(
        handle, mouse.natural_scrolling);
  if (libinput_device_config_dwt_is_available(handle))
    libinput_device_config_dwt_set_enabled(
        handle, mouse.disable_while_typing ? LIBINPUT_CONFIG_DWT_ENABLED
                                           : LIBINPUT_CONFIG_DWT_DISABLED);
  if (libinput_device_config_middle_emulation_is_available(handle))
    libinput_device_config_middle_emulation_set_enabled(
        handle, mouse.middle_emulation
                    ? LIBINPUT_CONFIG_MIDDLE_EMULATION_ENABLED
                    : LIBINPUT_CONFIG_MIDDLE_EMULATION_DISABLED);
  const auto modes = libinput_device_config_scroll_get_methods(handle);
  if (modes) {
    const auto method =
        mouse.scroll_method == "edge"         ? LIBINPUT_CONFIG_SCROLL_EDGE
        : mouse.scroll_method == "two-finger" ? LIBINPUT_CONFIG_SCROLL_2FG
        : mouse.scroll_method == "button"
            ? LIBINPUT_CONFIG_SCROLL_ON_BUTTON_DOWN
        : mouse.scroll_method == "none"
            ? LIBINPUT_CONFIG_SCROLL_NO_SCROLL
            : libinput_device_config_scroll_get_default_method(handle);
    if (method == LIBINPUT_CONFIG_SCROLL_NO_SCROLL || (modes & method))
      libinput_device_config_scroll_set_method(handle, method);
  }
  if (libinput_device_config_left_handed_is_available(handle))
    libinput_device_config_left_handed_set(handle, mouse.left_handed);
}

void CompositorImpl::handle_keyboard_modifiers(wl_listener *listener,
                                               void *data) {
  Keyboard *keyboard = wl_container_of(listener, keyboard, modifiers);
  CompositorImpl *impl = keyboard->impl;
  wlr_seat_set_keyboard(impl->seat, keyboard->wlr_keyboard);
  wlr_seat_keyboard_notify_modifiers(impl->seat,
                                     &keyboard->wlr_keyboard->modifiers);
  (void)data;
}

void CompositorImpl::handle_keyboard_key(wl_listener *listener, void *data) {
  Keyboard *keyboard = wl_container_of(listener, keyboard, key);
  auto *event = static_cast<wlr_keyboard_key_event *>(data);
  CompositorImpl *impl = keyboard->impl;
  wlr_seat_set_keyboard(impl->seat, keyboard->wlr_keyboard);
  impl->process_key(*keyboard, *event);
}

void CompositorImpl::handle_keyboard_destroy(wl_listener *listener,
                                             void *data) {
  Keyboard *keyboard = wl_container_of(listener, keyboard, destroy);
  CompositorImpl *impl = keyboard->impl;
  auto *device = keyboard->wlr_keyboard;
  const bool was_active = wlr_seat_get_keyboard(impl->seat) == device;
  if (was_active) {
    const auto time = static_cast<uint32_t>(now_ms());
    for (size_t i = 0; i < device->num_keycodes; ++i) {
      const auto key = device->keycodes[i];
      if (key >= keyboard->consumed_keys.size() || !keyboard->consumed_keys[key])
        wlr_seat_keyboard_notify_key(impl->seat, time, key, WL_KEYBOARD_KEY_STATE_RELEASED);
    }
    const wlr_keyboard_modifiers cleared{};
    wlr_seat_keyboard_notify_modifiers(impl->seat, &cleared);
  }
  wl_list_remove(&keyboard->modifiers.link);
  wl_list_remove(&keyboard->key.link);
  wl_list_remove(&keyboard->destroy.link);
  xkb_context_unref(keyboard->xkb_context);
  impl->keyboards.erase(
      std::remove_if(impl->keyboards.begin(), impl->keyboards.end(),
                     [keyboard](const std::unique_ptr<Keyboard> &candidate) {
                       return candidate.get() == keyboard;
                     }),
      impl->keyboards.end());
  uint32_t caps = WL_SEAT_CAPABILITY_POINTER;
  if (!impl->keyboards.empty()) {
    caps |= WL_SEAT_CAPABILITY_KEYBOARD;
  }
  if (was_active)
    wlr_seat_set_keyboard(impl->seat, impl->keyboards.empty() ? nullptr
                                                            : impl->keyboards.back()->wlr_keyboard);
  wlr_seat_set_capabilities(impl->seat, caps);
  (void)data;
}

void CompositorImpl::handle_cursor_motion(wl_listener *listener, void *data) {
  CompositorImpl *impl = CompositorListener::from(listener);
  auto *event = static_cast<wlr_pointer_motion_event *>(data);
  impl->note_input_activity();
  if (!impl->capture_overlay && impl->cursor_mode == CursorMode::Passthrough)
    wlr_relative_pointer_manager_v1_send_relative_motion(
        impl->relative_pointer_manager, impl->seat,
        static_cast<uint64_t>(event->time_msec) * 1000, event->delta_x,
        event->delta_y, event->unaccel_dx, event->unaccel_dy);
  impl->update_constraint();
  double dx = event->delta_x, dy = event->delta_y;
  if (!impl->constrain_motion(dx, dy))
    return;
  if (impl->constraint_active)
    wlr_cursor_warp(impl->cursor, &event->pointer->base,
                    impl->cursor->x + dx, impl->cursor->y + dy);
  else
    wlr_cursor_move(impl->cursor, &event->pointer->base, dx, dy);
  impl->process_cursor_motion(event->time_msec);
}

void CompositorImpl::handle_cursor_motion_absolute(wl_listener *listener,
                                                   void *data) {
  CompositorImpl *impl = CompositorListener::from(listener);
  auto *event = static_cast<wlr_pointer_motion_absolute_event *>(data);
  impl->note_input_activity();
  impl->update_constraint();
  if (impl->constraint_active) {
    double x, y;
    wlr_cursor_absolute_to_layout_coords(impl->cursor, &event->pointer->base,
                                         event->x, event->y, &x, &y);
    double dx = x - impl->cursor->x, dy = y - impl->cursor->y;
    if (!impl->constrain_motion(dx, dy))
      return;
    wlr_cursor_warp(impl->cursor, &event->pointer->base,
                    impl->cursor->x + dx, impl->cursor->y + dy);
  } else {
    wlr_cursor_warp_absolute(impl->cursor, &event->pointer->base, event->x,
                             event->y);
  }
  impl->process_cursor_motion(event->time_msec);
}

void CompositorImpl::handle_cursor_button(wl_listener *listener, void *data) {
  CompositorImpl *impl = CompositorListener::from(listener);
  auto *event = static_cast<wlr_pointer_button_event *>(data);
  const auto found = std::ranges::find_if(impl->pointers, [event](const auto &device) {
    return device->input == &event->pointer->base;
  });
  if (found == impl->pointers.end())
    return;
  auto &buttons = (*found)->buttons;
  const bool down = event->state == WL_POINTER_BUTTON_STATE_PRESSED;
  if (down == std::ranges::contains(buttons, event->button))
    return;
  if (down)
    buttons.push_back(event->button);
  else
    std::erase(buttons, event->button);
  if (std::ranges::any_of(impl->pointers, [&](const auto &device) {
        return device != *found && std::ranges::contains(device->buttons, event->button);
      }))
    return;
  impl->process_cursor_button(event->time_msec, event->button, event->state);
}

void CompositorImpl::handle_cursor_axis(wl_listener *listener, void *data) {
  CompositorImpl *impl = CompositorListener::from(listener);
  auto *event = static_cast<wlr_pointer_axis_event *>(data);
  impl->note_input_activity();
  if (impl->capture_overlay)
    return;
  wlr_seat_pointer_notify_axis(impl->seat, event->time_msec, event->orientation,
                               event->delta, event->delta_discrete,
                               event->source, event->relative_direction);
}

void CompositorImpl::handle_cursor_frame(wl_listener *listener, void *data) {
  CompositorImpl *impl = CompositorListener::from(listener);
  wlr_seat_pointer_notify_frame(impl->seat);
  (void)data;
}

void CompositorImpl::handle_seat_request_cursor(wl_listener *listener,
                                                void *data) {
  CompositorImpl *impl = CompositorListener::from(listener);
  auto *event = static_cast<wlr_seat_pointer_request_set_cursor_event *>(data);
  if (!impl->capture_overlay &&
      impl->seat->pointer_state.focused_client == event->seat_client) {
    impl->client_cursor = true;
    wlr_cursor_set_surface(impl->cursor, event->surface, event->hotspot_x,
                           event->hotspot_y);
  }
}

void CompositorImpl::handle_seat_request_selection(wl_listener *listener,
                                                   void *data) {
  CompositorImpl *impl = CompositorListener::from(listener);
  auto *event = static_cast<wlr_seat_request_set_selection_event *>(data);
  wlr_seat_set_selection(impl->seat, event->source, event->serial);
}

void CompositorImpl::handle_seat_request_primary_selection(
    wl_listener *listener, void *data) {
  CompositorImpl *impl = CompositorListener::from(listener);
  auto *event =
      static_cast<wlr_seat_request_set_primary_selection_event *>(data);
  wlr_seat_set_primary_selection(impl->seat, event->source, event->serial);
}

// ---------------------------------------------------------------------------
// XDG shell
// ---------------------------------------------------------------------------

void CompositorImpl::handle_new_xdg_toplevel(wl_listener *listener,
                                             void *data) {
  CompositorImpl *impl = CompositorListener::from(listener);
  auto *toplevel = static_cast<wlr_xdg_toplevel *>(data);
  log_debug("New xdg toplevel: app_id='{}'",
            toplevel->app_id ? toplevel->app_id : "");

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
  view->group->node.data = &view->scene_owner;
  const int border_width =
      static_cast<int>(impl->config().appearance.border_width);
  float border_color[4];
  color_array(impl->config().appearance.unfocused_border, border_color);
  view->border = wlr_scene_rect_create(view->group, 1, 1, border_color);
  wlr_scene_node_set_position(&view->border->node, -border_width,
                              -border_width);
  view->surface_tree =
      wlr_scene_xdg_surface_create(view->group, toplevel->base);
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
  wl_signal_add(&toplevel->events.request_fullscreen,
                &view->request_fullscreen);
  view->request_maximize.notify = handle_xdg_request_maximize;
  wl_signal_add(&toplevel->events.request_maximize, &view->request_maximize);
  view->set_title.notify = handle_xdg_set_title;
  wl_signal_add(&toplevel->events.set_title, &view->set_title);
  view->set_app_id.notify = handle_xdg_set_app_id;
  wl_signal_add(&toplevel->events.set_app_id, &view->set_app_id);
  view->set_parent.notify = handle_view_set_parent;
  wl_signal_add(&toplevel->events.set_parent, &view->set_parent);

  impl->views.push_back(std::move(view));
}

void CompositorImpl::handle_xdg_map(wl_listener *listener, void *data) {
  View *view = wl_container_of(listener, view, map);
  CompositorImpl *impl = view->impl;
  log_debug("XDG mapped title='{}' app_id='{}'", view->title, view->app_id);
  view->mapped = true;
  pid_t client_pid = 0;
  wl_client_get_credentials(wl_resource_get_client(view->xdg->base->resource),
                            &client_pid, nullptr, nullptr);
  // GTK falls back to the program name when its application cannot register on
  // D-Bus.
  const bool nocturne = view->app_id == "io.instantos.nocturne.launcher" ||
                        (view->app_id == "nocturne-launcher" &&
                         client_pid > 0 && client_pid == impl->launcher_pid);
  if (nocturne) {
    view->launcher = true;
    view->floating = true;
    if (std::ranges::any_of(impl->views, [view](const auto &other) {
          return other.get() != view && other->mapped && other->launcher;
        })) {
      wlr_scene_node_set_enabled(&view->group->node, false);
      impl->close_view(view);
      return;
    }
    view->output = impl->focused_or_first_output();
    if (view->output) {
      view->workspace = view->output->active_workspace;
      const auto &area = view->output->usable;
      const auto &size = view->xdg->base->geometry;
      const int width = std::clamp(size.width, 1, std::max(1, area.width));
      const int height = std::clamp(size.height, 1, std::max(1, area.height));
      impl->apply_geometry(view,
                           {area.x + (area.width - width) / 2,
                            area.y + std::max(0, (area.height - height) / 3),
                            width, height},
                           false);
    }
    impl->launcher_previous_focus =
        impl->focused_view ? impl->focused_view->id : 0;
    wlr_scene_node_reparent(&view->group->node, impl->overlay_tree);
    wlr_scene_node_set_enabled(&view->group->node, true);
    impl->focus_view(view);
    return;
  }
  View *parent = view->xdg->parent
                     ? impl->view_from_surface(view->xdg->parent->base->surface)
                     : nullptr;
  view->dialog = view->xdg->parent != nullptr;
  view->floating = view->floating || view->dialog ||
                   impl->config().layout.mode == "floating";
  const auto *rule = impl->matching_rule(view);
  if (!view->dialog && rule && rule->placement != "default")
    view->floating = rule->placement == "floating";
  view->ignore_auto_focus = rule && rule->ignore_focus;
  if (auto *output = impl->rule_output(
          rule, parent && parent->mapped ? parent->output : view->output)) {
    int workspace = output->active_workspace;
    if (parent && parent->mapped && parent->output == output)
      workspace = parent->workspace;
    else if (view->output == output)
      workspace = view->workspace;
    if (rule && rule->workspace > 0 &&
        rule->workspace <= static_cast<int>(output->workspaces.size()))
      workspace = rule->workspace - 1;
    impl->add_view_to_workspace(view, output, workspace);
    const auto &anchor = parent && parent->mapped && parent->output == output
                             ? parent->target
                             : output->usable;
    impl->place_floating(view, rule, anchor, view->xdg->base->geometry);
  }
  impl->position_view_layer(view);
  impl->restack_transients(view);
  impl->update_foreign_toplevel(view);
  if (view->output) {
    impl->update_visibility(view->output);
    impl->retile(view->output);
    if (view->fullscreen !=
        (view->xdg->requested.fullscreen || (rule && rule->fullscreen))) {
      impl->toggle_fullscreen(view);
    }
  }
  if (!view->override_redirect && !view->ignore_auto_focus &&
      !(rule && view->output &&
        view->workspace != view->output->active_workspace)) {
    impl->focus_view(view, true);
  }
  impl->notify_state();
  (void)data;
}

void CompositorImpl::unmap_view(View *view) {
  const bool was_focused = focused_view == view;
  view->mapped = false;
  view->animating = false;
  if (view->fullscreen && view->group) {
    view->fullscreen = false;
    position_view_layer(view);
  }
  restack_transients(view);
  remove_view_from_workspace(view);
  destroy_foreign_toplevel(view);
  if (view->output) {
    update_visibility(view->output);
    retile(view->output);
  }
  if (was_focused) {
    if (!exclusive_layer_focused())
      wlr_seat_keyboard_clear_focus(seat);
    const auto previous =
        view->launcher
            ? std::ranges::find_if(views,
                                   [this](const auto &item) {
                                     return item->mapped &&
                                            item->id == launcher_previous_focus;
                                   })
            : views.end();
    if (previous != views.end())
      focus_view(previous->get());
    else
      focus_next(view->output, 1);
  }
  if (view->launcher && was_focused)
    launcher_previous_focus = 0;
  notify_state();
}

void CompositorImpl::handle_xdg_unmap(wl_listener *listener, void *data) {
  View *view = wl_container_of(listener, view, unmap);
  view->impl->unmap_view(view);
  (void)data;
}

void CompositorImpl::handle_xdg_commit(wl_listener *listener, void *data) {
  View *view = wl_container_of(listener, view, commit);
  if (view->xdg && view->xdg->base->initial_commit) {
    wlr_xdg_toplevel_set_size(view->xdg, 0, 0);
  }
  (void)data;
}

void CompositorImpl::handle_xdg_destroy(wl_listener *listener, void *data) {
  View *view = wl_container_of(listener, view, destroy);
  CompositorImpl *impl = view->impl;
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
  wl_list_remove(&view->set_parent.link);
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
  Output *output = view->output;
  impl->views.erase(
      std::remove_if(impl->views.begin(), impl->views.end(),
                     [view](const std::unique_ptr<View> &candidate) {
                       return candidate.get() == view;
                     }),
      impl->views.end());
  if (output) {
    impl->retile(output);
  }
  impl->notify_state();
  (void)data;
}

void CompositorImpl::handle_xdg_request_move(wl_listener *listener,
                                             void *data) {
  View *view = wl_container_of(listener, view, request_move);
  auto *event = static_cast<wlr_xdg_toplevel_move_event *>(data);
  if (wlr_seat_validate_pointer_grab_serial(
          view->impl->seat, view->xdg->base->surface, event->serial)) {
    view->impl->begin_interactive(view, CursorMode::Move, 0);
  }
}

void CompositorImpl::handle_xdg_request_resize(wl_listener *listener,
                                               void *data) {
  View *view = wl_container_of(listener, view, request_resize);
  auto *event = static_cast<wlr_xdg_toplevel_resize_event *>(data);
  if (wlr_seat_validate_pointer_grab_serial(
          view->impl->seat, view->xdg->base->surface, event->serial)) {
    view->impl->begin_interactive(view, CursorMode::Resize, event->edges);
  }
}

void CompositorImpl::handle_xdg_request_fullscreen(wl_listener *listener,
                                                   void *data) {
  View *view = wl_container_of(listener, view, request_fullscreen);
  if (view->xdg && view->xdg->base->initialized) {
    if (view->mapped && view->output &&
        view->fullscreen != view->xdg->requested.fullscreen) {
      view->impl->toggle_fullscreen(view);
    } else {
      wlr_xdg_surface_schedule_configure(view->xdg->base);
    }
  }
  (void)data;
}

void CompositorImpl::handle_xdg_request_maximize(wl_listener *listener,
                                                 void *data) {
  View *view = wl_container_of(listener, view, request_maximize);
  if (view->xdg && view->xdg->base->initialized) {
    wlr_xdg_surface_schedule_configure(view->xdg->base);
  }
  (void)data;
}

void CompositorImpl::handle_xdg_set_title(wl_listener *listener, void *data) {
  View *view = wl_container_of(listener, view, set_title);
  if (view->xdg && view->xdg->title) {
    view->title = view->xdg->title;
    view->impl->update_foreign_toplevel(view);
    view->impl->notify_state();
  }
  (void)data;
}

void CompositorImpl::handle_xdg_set_app_id(wl_listener *listener, void *data) {
  View *view = wl_container_of(listener, view, set_app_id);
  if (view->xdg && view->xdg->app_id) {
    view->app_id = view->xdg->app_id;
    view->impl->update_foreign_toplevel(view);
    view->impl->notify_state();
  }
  (void)data;
}

void CompositorImpl::handle_xdg_associate(wl_listener *listener, void *data) {
  (void)listener;
  (void)data;
}

void CompositorImpl::handle_xdg_dissociate(wl_listener *listener, void *data) {
  (void)listener;
  (void)data;
}

void CompositorImpl::handle_new_xdg_popup(wl_listener *listener, void *data) {
  CompositorImpl *impl = CompositorListener::from(listener);
  auto *xdg_popup = static_cast<wlr_xdg_popup *>(data);
  if (xdg_popup->parent) {
    impl->add_popup(xdg_popup,
                    static_cast<wlr_scene_tree *>(xdg_popup->parent->data));
  }
}

void CompositorImpl::add_popup(wlr_xdg_popup *xdg_popup,
                               wlr_scene_tree *parent) {
  if (!parent || xdg_popup->base->data) {
    return;
  }
  auto *tree = wlr_scene_xdg_surface_create(parent, xdg_popup->base);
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

void CompositorImpl::handle_popup_commit(wl_listener *listener, void *data) {
  Popup *popup = wl_container_of(listener, popup, commit);
  if (popup->popup->base->initial_commit) {
    wlr_xdg_surface_schedule_configure(popup->popup->base);
  }
  (void)data;
}

void CompositorImpl::handle_popup_destroy(wl_listener *listener, void *data) {
  Popup *popup = wl_container_of(listener, popup, destroy);
  CompositorImpl *impl = popup->impl;
  popup->popup->base->data = nullptr;
  popup->popup->base->surface->data = nullptr;
  wl_list_remove(&popup->commit.link);
  wl_list_remove(&popup->destroy.link);
  impl->popups.erase(
      std::remove_if(impl->popups.begin(), impl->popups.end(),
                     [popup](const std::unique_ptr<Popup> &candidate) {
                       return candidate.get() == popup;
                     }),
      impl->popups.end());
  (void)data;
}

void CompositorImpl::handle_new_decoration(wl_listener *listener, void *data) {
  (void)listener;
  auto *decoration = static_cast<wlr_xdg_toplevel_decoration_v1 *>(data);
  if (decoration->toplevel->base->initialized) {
    wlr_xdg_toplevel_decoration_v1_set_mode(
        decoration, WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
  }
}

// ---------------------------------------------------------------------------
// Layer shell
// ---------------------------------------------------------------------------

void CompositorImpl::handle_new_layer_surface(wl_listener *listener,
                                              void *data) {
  CompositorImpl *impl = CompositorListener::from(listener);
  auto *layer_surface = static_cast<wlr_layer_surface_v1 *>(data);

  Output *output = layer_surface->output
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

  auto *parent = impl->layer_tree(layer_surface->current.layer);
  layer->scene = wlr_scene_layer_surface_v1_create(parent, layer_surface);
  if (!layer->scene) {
    wl_resource_post_no_memory(layer_surface->resource);
    wlr_layer_surface_v1_destroy(layer_surface);
    return;
  }
  layer->scene->tree->node.data = &layer->scene_owner;
  layer_surface->surface->data = layer->scene->tree;

  layer->commit.notify = handle_layer_commit;
  wl_signal_add(&layer_surface->surface->events.commit, &layer->commit);
  layer->destroy.notify = handle_layer_destroy;
  wl_signal_add(&layer_surface->events.destroy, &layer->destroy);
  layer->new_popup.notify = handle_new_layer_popup;
  wl_signal_add(&layer_surface->events.new_popup, &layer->new_popup);

  auto *raw = layer.get();
  impl->layer_surfaces.push_back(std::move(layer));
  handle_layer_commit(&raw->commit, nullptr);
}

void CompositorImpl::handle_new_layer_popup(wl_listener *listener, void *data) {
  LayerSurface *layer = wl_container_of(listener, layer, new_popup);
  layer->impl->add_popup(static_cast<wlr_xdg_popup *>(data),
                         layer->scene->tree);
}

bool CompositorImpl::exclusive_layer_focused() const {
  return focused_layer && focused_layer->surface->surface->mapped &&
         focused_layer->surface->current.keyboard_interactive ==
             ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE;
}

void CompositorImpl::restore_layer_focus() {
  focused_layer = nullptr;
  for (auto kind :
       {ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, ZWLR_LAYER_SHELL_V1_LAYER_TOP}) {
    for (const auto &layer : std::views::reverse(layer_surfaces)) {
      const auto &state = layer->surface->current;
      if (layer->surface->surface->mapped && state.layer == kind &&
          state.keyboard_interactive ==
              ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE) {
        focused_layer = layer.get();
        enter_keyboard(layer->surface->surface);
        return;
      }
    }
  }
  if (focused_view)
    focus_view(focused_view, false);
  else
    wlr_seat_keyboard_clear_focus(seat);
}

void CompositorImpl::handle_layer_commit(wl_listener *listener, void *) {
  LayerSurface *layer = wl_container_of(listener, layer, commit);
  CompositorImpl *impl = layer->impl;
  const auto &state = layer->surface->current;
  const bool mapped = layer->surface->surface->mapped;
  const bool mapping_changed = mapped != layer->mapped;
  const auto layout = [](const wlr_layer_surface_v1_state &value) {
    return std::tie(value.layer, value.anchor, value.exclusive_zone,
                    value.exclusive_edge, value.desired_width,
                    value.desired_height, value.margin.top, value.margin.right,
                    value.margin.bottom, value.margin.left);
  };
  const bool layout_changed =
      !layer->layout_state || layout(*layer->layout_state) != layout(state);
  const bool keyboard_changed =
      !layer->layout_state ||
      layer->layout_state->keyboard_interactive != state.keyboard_interactive;
  layer->mapped = mapped;
  layer->layout_state = state;
  if (layer->output &&
      (layout_changed || mapping_changed || layer->surface->initial_commit)) {
    impl->arrange_output(layer->output, false);
    impl->notify_state();
  }
  if (mapping_changed || keyboard_changed) {
    if (mapped && state.keyboard_interactive ==
                      ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE) {
      impl->restore_layer_focus();
    } else if (impl->focused_layer == layer &&
               (!mapped ||
                state.keyboard_interactive ==
                    ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE)) {
      impl->restore_layer_focus();
    }
  }
}

void CompositorImpl::handle_layer_destroy(wl_listener *listener, void *) {
  LayerSurface *layer = wl_container_of(listener, layer, destroy);
  CompositorImpl *impl = layer->impl;
  wl_list_remove(&layer->commit.link);
  wl_list_remove(&layer->destroy.link);
  wl_list_remove(&layer->new_popup.link);
  layer->surface->surface->data = nullptr;
  const bool was_focused = impl->focused_layer == layer;
  Output *output = layer->output;
  std::erase_if(impl->layer_surfaces, [layer](const auto &candidate) {
    return candidate.get() == layer;
  });
  if (output)
    impl->arrange_output(output, false);
  if (was_focused)
    impl->restore_layer_focus();
  impl->notify_state();
}

// ---------------------------------------------------------------------------
// XWayland
// ---------------------------------------------------------------------------

void CompositorImpl::setup_x11_view(View *view) {
  if (!view || !view->x11 || !view->x11->surface || view->group) {
    return;
  }
  wlr_xwayland_surface *x11 = view->x11;
  view->group = wlr_scene_tree_create(window_tree);
  view->group->node.data = &view->scene_owner;
  const int border_width = static_cast<int>(config().appearance.border_width);
  float border_color[4];
  color_array(config().appearance.unfocused_border, border_color);
  view->border = wlr_scene_rect_create(view->group, 1, 1, border_color);
  wlr_scene_node_set_position(&view->border->node, -border_width,
                              -border_width);
  view->surface_tree =
      wlr_scene_subsurface_tree_create(view->group, x11->surface);

  view->x_map.notify = handle_x11_map;
  wl_signal_add(&x11->surface->events.map, &view->x_map);
  view->x_unmap.notify = handle_x11_unmap;
  wl_signal_add(&x11->surface->events.unmap, &view->x_unmap);
}

void CompositorImpl::handle_xwayland_surface(wl_listener *listener,
                                             void *data) {
  CompositorImpl *impl = CompositorListener::from(listener);
  auto *x11 = static_cast<wlr_xwayland_surface *>(data);

  auto view = std::make_unique<View>();
  view->impl = impl;
  view->id = impl->next_view_id++;
  view->kind = ViewKind::X11;
  view->x11 = x11;
  view->override_redirect = x11->override_redirect;
  view->floating = x11->override_redirect || x11->parent != nullptr;
  view->dialog = x11->parent != nullptr;
  impl->update_x11_metadata(view.get());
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
  view->request_fullscreen.notify = handle_x11_request_fullscreen;
  wl_signal_add(&x11->events.request_fullscreen, &view->request_fullscreen);
  view->set_parent.notify = handle_view_set_parent;
  wl_signal_add(&x11->events.set_parent, &view->set_parent);
  view->set_title.notify = handle_x11_set_title;
  wl_signal_add(&x11->events.set_title, &view->set_title);
  view->set_app_id.notify = handle_x11_set_class;
  wl_signal_add(&x11->events.set_class, &view->set_app_id);

  View *raw = view.get();
  impl->views.push_back(std::move(view));
  impl->setup_x11_view(raw);
}

void CompositorImpl::handle_x11_associate(wl_listener *listener, void *data) {
  View *view = wl_container_of(listener, view, associate);
  view->impl->setup_x11_view(view);
  (void)data;
}

void CompositorImpl::handle_x11_dissociate(wl_listener *listener, void *data) {
  View *view = wl_container_of(listener, view, dissociate);
  CompositorImpl *impl = view->impl;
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

void CompositorImpl::handle_x11_map(wl_listener *listener, void *data) {
  View *view = wl_container_of(listener, view, x_map);
  CompositorImpl *impl = view->impl;
  impl->update_x11_metadata(view);
  view->mapped = true;
  view->dialog = view->x11->parent != nullptr;
  view->floating = view->floating || view->dialog ||
                   impl->config().layout.mode == "floating";
  const auto *rule = impl->matching_rule(view);
  if (!view->dialog && !view->override_redirect && rule &&
      rule->placement != "default")
    view->floating = rule->placement == "floating";
  view->ignore_auto_focus = rule && rule->ignore_focus;
  auto *parent = impl->transient_parent(view);
  if (auto *output = impl->rule_output(
          rule, parent && parent->mapped ? parent->output : view->output)) {
    int workspace =
        view->output == output ? view->workspace : output->active_workspace;
    if (parent && parent->mapped && parent->output == output)
      workspace = parent->workspace;
    if (rule && rule->workspace > 0 &&
        rule->workspace <= static_cast<int>(output->workspaces.size()))
      workspace = rule->workspace - 1;
    impl->add_view_to_workspace(view, output, workspace);
  }
  if (view->floating && view->x11) {
    auto box = wlr_box{view->x11->x, view->x11->y, view->x11->width,
                       view->x11->height};
    if (view->output && !view->override_redirect) {
      const auto &anchor =
          parent && parent->mapped && parent->output == view->output
              ? parent->target
              : view->output->usable;
      impl->place_floating(view, rule, anchor, box);
    } else {
      view->target = box;
      wlr_scene_node_set_position(&view->group->node, box.x, box.y);
    }
  }
  impl->position_view_layer(view);
  impl->restack_transients(view);
  impl->update_foreign_toplevel(view);
  if (view->output) {
    impl->update_visibility(view->output);
    impl->retile(view->output);
  }
  if ((view->x11->fullscreen || (rule && rule->fullscreen)) && view->output &&
      !view->fullscreen)
    impl->toggle_fullscreen(view);
  if (!view->override_redirect && !view->ignore_auto_focus &&
      !(rule && view->output &&
        view->workspace != view->output->active_workspace)) {
    impl->focus_view(view, true);
  }
  impl->notify_state();
  (void)data;
}

void CompositorImpl::handle_x11_unmap(wl_listener *listener, void *data) {
  View *view = wl_container_of(listener, view, x_unmap);
  view->impl->unmap_view(view);
  (void)data;
}

void CompositorImpl::handle_x11_destroy(wl_listener *listener, void *data) {
  View *view = wl_container_of(listener, view, destroy);
  CompositorImpl *impl = view->impl;
  wl_list_remove(&view->associate.link);
  wl_list_remove(&view->dissociate.link);
  if (view->group) {
    wl_list_remove(&view->x_map.link);
    wl_list_remove(&view->x_unmap.link);
  }
  wl_list_remove(&view->destroy.link);
  wl_list_remove(&view->request_configure.link);
  wl_list_remove(&view->request_activate.link);
  wl_list_remove(&view->request_fullscreen.link);
  wl_list_remove(&view->set_parent.link);
  wl_list_remove(&view->set_title.link);
  wl_list_remove(&view->set_app_id.link);
  impl->remove_view_from_workspace(view);
  impl->destroy_foreign_toplevel(view);
  if (view->group) {
    wlr_scene_node_destroy(&view->group->node);
    view->group = nullptr;
  }
  Output *output = view->output;
  impl->views.erase(
      std::remove_if(impl->views.begin(), impl->views.end(),
                     [view](const std::unique_ptr<View> &candidate) {
                       return candidate.get() == view;
                     }),
      impl->views.end());
  if (output) {
    impl->retile(output);
  }
  impl->notify_state();
  (void)data;
}

void CompositorImpl::handle_x11_request_configure(wl_listener *listener,
                                                  void *data) {
  View *view = wl_container_of(listener, view, request_configure);
  auto *event = static_cast<wlr_xwayland_surface_configure_event *>(data);
  if (view->floating || view->override_redirect) {
    wlr_xwayland_surface_configure(view->x11, event->x, event->y, event->width,
                                   event->height);
    view->target = wlr_box{event->x, event->y, event->width, event->height};
    if (view->group)
      wlr_scene_node_set_position(&view->group->node, event->x, event->y);
    view->impl->update_border(view);
  }
}

void CompositorImpl::handle_x11_request_activate(wl_listener *listener,
                                                 void *data) {
  View *view = wl_container_of(listener, view, request_activate);
  view->impl->focus_view(view, true);
  (void)data;
}

void CompositorImpl::handle_x11_request_fullscreen(wl_listener *listener,
                                                   void *) {
  View *view = wl_container_of(listener, view, request_fullscreen);
  if (view->mapped && view->fullscreen != view->x11->fullscreen)
    view->impl->toggle_fullscreen(view);
}

void CompositorImpl::update_x11_metadata(View *view) {
  const auto *x11 = view->x11;
  const std::string title = x11->title ? x11->title : "";
  const std::string app = x11->class_     ? x11->class_
                          : x11->instance ? x11->instance
                                          : "";
  if (view->title == title && view->app_id == app)
    return;
  view->title = title;
  view->app_id = app;
  if (!view->mapped)
    return;
  update_foreign_toplevel(view);
  notify_state();
}

void CompositorImpl::handle_x11_set_title(wl_listener *listener, void *) {
  View *view = wl_container_of(listener, view, set_title);
  view->impl->update_x11_metadata(view);
}

void CompositorImpl::handle_x11_set_class(wl_listener *listener, void *) {
  View *view = wl_container_of(listener, view, set_app_id);
  view->impl->update_x11_metadata(view);
}

// ---------------------------------------------------------------------------
// Animation
// ---------------------------------------------------------------------------

int CompositorImpl::handle_animation_timer(void *data) {
  auto *impl = static_cast<CompositorImpl *>(data);
  if (!impl) {
    return 0;
  }
  const int duration = std::max(impl->config().animations.duration, 1);
  bool any = false;
  for (auto &view : impl->views) {
    if (!view->animating || !view->group) {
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
  root["wayland_socket"] = socket_name;
  root["version"] = build::version;
  root["config_valid"] = config().valid;
  root["settings"] = active_settings;
  root["revision"] = build::revision;
  root["build_type"] = build::type;
  root["wlroots"] = SILENWM_WLROOTS_VERSION;
  root["xwayland"] = xwayland != nullptr;
  root["screencopy"] = screencopy_manager != nullptr;
  root["image_copy_capture"] = image_copy_capture;
  root["renderer"] = wlr_renderer_is_pixman(renderer) ? "Pixman"
                     : wlr_renderer_is_gles2(renderer)
                         ? "GLES2"
                         : "Vulkan or driver renderer";
  root["backend"] = outputs.empty() ? "No active outputs"
                    : wlr_backend_is_drm(outputs.front()->wlr_output->backend)
                        ? "DRM"
                    : wlr_backend_is_wl(outputs.front()->wlr_output->backend)
                        ? "Wayland"
                        : "Headless or other";

  Json::Value outputs_json(Json::arrayValue);
  for (const auto &output : outputs) {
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
    item["scale"] = output->wlr_output->scale;
    auto *native = output->wlr_output;
    item["make"] = native->make ? native->make : "";
    item["model"] = native->model ? native->model : "";
    item["physical_width"] = native->phys_width;
    item["physical_height"] = native->phys_height;
    item["enabled"] = native->enabled;
    item["adaptive_sync_supported"] = native->adaptive_sync_supported;
    item["adaptive_sync"] =
        native->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED;
    int logical_width, logical_height;
    wlr_output_effective_resolution(native, &logical_width, &logical_height);
    item["logical_width"] = logical_width;
    item["logical_height"] = logical_height;
    item["pixel_width"] = output->wlr_output->width;
    item["pixel_height"] = output->wlr_output->height;
    item["refresh_mhz"] = output->wlr_output->refresh;
    item["transform"] = static_cast<int>(output->wlr_output->transform);
    const auto full = wlr_output_layout_get(output_layout, output->wlr_output);
    item["position_x"] = full ? full->x : 0;
    item["position_y"] = full ? full->y : 0;
    item["modes"] = Json::Value(Json::arrayValue);
    wlr_output_mode *mode;
    wl_list_for_each(mode, &output->wlr_output->modes, link) {
      Json::Value available;
      available["width"] = mode->width;
      available["height"] = mode->height;
      available["refresh_mhz"] = mode->refresh;
      item["modes"].append(std::move(available));
    }
    item["focused"] = output.get() == focused_output;
    outputs_json.append(item);
  }
  root["outputs"] = outputs_json;
  root["identify_outputs"] = identifying_outputs;
  root["screenshot_serial"] = Json::Int64(screenshot_serial);
  root["screenshot_selecting"] = capture_overlay != nullptr;
  root["display_trial"] = display_trial ? display_trial->next.name : "";
  root["pointers"] = Json::Value(Json::arrayValue);
  root["pointer_state"] = Json::Value(Json::arrayValue);
  for (const auto &pointer : pointers) {
    auto *handle = pointer->handle;
    if (!handle)
      continue;
    Json::Value device;
    device["name"] = pointer->input->name;
    device["speed"] = libinput_device_config_accel_is_available(handle) != 0;
    device["flat"] = (libinput_device_config_accel_get_profiles(handle) &
                      LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT) != 0;
    device["adaptive"] = (libinput_device_config_accel_get_profiles(handle) &
                          LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE) != 0;
    device["natural"] =
        libinput_device_config_scroll_has_natural_scroll(handle) != 0;
    const bool touchpad =
        libinput_device_config_tap_get_finger_count(handle) > 0;
    device["tap"] = touchpad;
    device["dwt"] = libinput_device_config_dwt_is_available(handle) != 0;
    device["middle"] =
        libinput_device_config_middle_emulation_is_available(handle) != 0;
    const auto scroll = libinput_device_config_scroll_get_methods(handle);
    device["edge"] = (scroll & LIBINPUT_CONFIG_SCROLL_EDGE) != 0;
    device["two-finger"] = (scroll & LIBINPUT_CONFIG_SCROLL_2FG) != 0;
    device["button"] = (scroll & LIBINPUT_CONFIG_SCROLL_ON_BUTTON_DOWN) != 0;
    device["can_disable"] = touchpad && touchpad_disable_safe();
    device["enable"] =
        touchpad && (libinput_device_config_send_events_get_modes(handle) &
                     LIBINPUT_CONFIG_SEND_EVENTS_DISABLED);
    device["left_handed"] =
        libinput_device_config_left_handed_is_available(handle) != 0;
    Json::Value runtime;
    runtime["acceleration_profile"] =
        acceleration_profile_name(libinput_device_config_accel_get_profile(handle));
    if (device["speed"].asBool())
      runtime["sensitivity"] = libinput_device_config_accel_get_speed(handle);
    if (touchpad)
      runtime["touchpad_enabled"] =
          libinput_device_config_send_events_get_mode(handle) == LIBINPUT_CONFIG_SEND_EVENTS_ENABLED;
    root["pointer_state"].append(std::move(runtime));
    root["pointers"].append(std::move(device));
  }

  Json::Value layers(Json::arrayValue);
  for (const auto &layer : layer_surfaces) {
    if (!layer->mapped || !layer->output)
      continue;
    Json::Value item;
    item["namespace"] = layer->surface->namespace_;
    item["output"] = layer->output->name;
    item["exclusive_zone"] = layer->surface->current.exclusive_zone;
    int x = 0, y = 0;
    wlr_scene_node_coords(&layer->scene->tree->node, &x, &y);
    item["x"] = x;
    item["y"] = y;
    item["width"] = layer->surface->surface->current.width;
    item["height"] = layer->surface->surface->current.height;
    layers.append(item);
  }
  root["layer_surfaces"] = layers;

  Json::Value windows(Json::arrayValue);
  for (const auto &view : views) {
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
    item["manageable"] = !view->launcher && !view->override_redirect;
    item["fullscreen"] = view->fullscreen;
    const auto *layer = view->group ? view->group->node.parent : nullptr;
    item["scene_layer"] = layer == overlay_tree ? "overlay"
                          : layer == fullscreen_dialog_tree
                              ? "fullscreen_dialog"
                          : layer == fullscreen_tree ? "fullscreen"
                          : layer == dialog_tree     ? "dialog"
                          : layer == floating_tree   ? "floating"
                                                     : "tiled";
    item["x"] = view->target.x;
    item["y"] = view->target.y;
    item["width"] = view->target.width;
    item["height"] = view->target.height;
    windows.append(item);
  }
  root["windows"] = windows;

  Json::Value workspaces_json(Json::arrayValue);
  for (const auto &output : outputs) {
    for (const auto &workspace : output->workspaces) {
      Json::Value item;
      item["index"] = workspace->index;
      item["output"] = output->name;
      item["active"] = workspace->index == output->active_workspace;
      const auto index = static_cast<size_t>(workspace->index);
      item["name"] = index < config().workspaces.names.size()
                         ? config().workspaces.names[index]
                         : "";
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

Compositor::Compositor(ConfigManager &config_manager)
    : impl_(std::make_unique<CompositorImpl>(config_manager, *this)) {
  impl_->rebuild_bindings();
}

Compositor::~Compositor() = default;

int Compositor::run() { return impl_->run(); }

void Compositor::terminate() { impl_->terminate(); }

wl_display *Compositor::display() const { return impl_->display; }

const Config &Compositor::config() const { return impl_->config(); }

ConfigManager &Compositor::config_manager() { return impl_->config_manager; }

bool Compositor::reload_config() { return impl_->reload_config(); }

bool Compositor::set_settings(const Json::Value &changes, std::string &error) {
  if (changes.isObject() && changes["mouse"].isObject()) {
    const auto &enabled = changes["mouse"]["touchpad_enabled"];
    if (enabled.isBool() && !enabled.asBool() &&
        !impl_->touchpad_disable_safe()) {
      error = "Keep a second pointing device connected before disabling the "
              "touchpad";
      return false;
    }
    const auto &profile = changes["mouse"]["acceleration_profile"];
    if (profile.isString() && (profile.asString() == "flat" || profile.asString() == "adaptive")) {
      const auto flag = profile.asString() == "flat" ? LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT
                                                    : LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE;
      const auto &pointers = impl_->pointers;
      if (std::ranges::any_of(pointers, [](const auto &pointer) { return pointer->handle; }) &&
          std::ranges::none_of(pointers, [flag](const auto &pointer) {
            return pointer->handle && (libinput_device_config_accel_get_profiles(pointer->handle) & flag);
          })) {
        error = "No connected pointing device supports the requested acceleration profile";
        return false;
      }
    }
  }
  if (!update_settings(impl_->config_manager, changes, error))
    return false;
  impl_->apply_configuration();
  return true;
}

bool Compositor::try_display(const Json::Value &request, std::string &error) {
  return impl_->try_display(request, error);
}

bool Compositor::finish_display(bool keep, std::string &error) {
  return impl_->finish_display(keep, error);
}

bool Compositor::record_shortcut(bool active) {
  if (active && (impl_->focused_layer || !impl_->focused_view ||
                 impl_->focused_view->app_id != "silen-settings"))
    return false;
  impl_->recording_until = active ? now_ms() + 15000 : 0;
  return true;
}

std::string Compositor::state_json() const { return impl_->state_json(); }

bool Compositor::focus_view(int id) {
  for (auto &view : impl_->views) {
    if (view->id == id && view->mapped) {
      impl_->focus_view(view.get(), true);
      return true;
    }
  }
  return false;
}

bool Compositor::close_view(int id) {
  for (auto &view : impl_->views) {
    if (view->id == id && view->mapped) {
      impl_->close_view(view.get());
      return true;
    }
  }
  return false;
}

bool Compositor::toggle_floating(int id) {
  for (auto &view : impl_->views) {
    if (view->id == id && view->mapped && view->output && !view->fullscreen) {
      impl_->toggle_floating(view.get());
      return true;
    }
  }
  return false;
}

bool Compositor::toggle_fullscreen(int id) {
  for (auto &view : impl_->views) {
    if (view->id == id && view->mapped && view->output) {
      impl_->toggle_fullscreen(view.get());
      return true;
    }
  }
  return false;
}

bool Compositor::focus_workspace(int index, const std::string &output_name) {
  Output *output = nullptr;
  if (!output_name.empty()) {
    for (auto &candidate : impl_->outputs) {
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
  for (auto &view : impl_->views) {
    if (view->id == id && view->mapped && view->output && index >= 0 &&
        index < static_cast<int>(view->output->workspaces.size())) {
      impl_->move_view_to_workspace(view.get(), index);
      return true;
    }
  }
  return false;
}

bool Compositor::screenshot(const std::string &mode, std::string &error) {
  return impl_->screenshot(mode, error);
}

bool Compositor::identify_outputs() { return impl_->identify_outputs(); }

bool Compositor::open_switcher() { return impl_->open_switcher(); }

bool Compositor::open_launcher() { return impl_->open_launcher(); }

bool Compositor::open_terminal() { return impl_->open_terminal(); }

bool Compositor::launch(const std::string &command) {
  return impl_->spawn_command(command) > 0;
}

void Compositor::quit() { impl_->terminate(); }

} // namespace silenwm
