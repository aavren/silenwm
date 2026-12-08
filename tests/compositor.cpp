#include "../src/core/compositor.cpp"

#include "ext-image-capture-source-v1-client.h"
#include "ext-image-copy-capture-v1-client.h"
#include "pointer-constraints-unstable-v1-client.h"
#include "relative-pointer-unstable-v1-client.h"
#include "xdg-shell-client.h"

#include <iostream>
#include <fstream>
#include <poll.h>
#include <stdexcept>
#include <sys/mman.h>
#include <wayland-client.h>

extern "C" {
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/interfaces/wlr_output.h>
#include <wlr/interfaces/wlr_pointer.h>
}

namespace {

void require(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}

struct Client {
  wl_display *connection = nullptr;
  wl_event_loop *loop;
  wl_display *server;
  wl_registry *registry = nullptr;
  wl_compositor *compositor = nullptr;
  wl_shm *shm = nullptr;
  wl_seat *seat = nullptr;
  wl_pointer *pointer = nullptr;
  xdg_wm_base *shell = nullptr;
  zwp_pointer_constraints_v1 *constraints = nullptr;
  zwp_relative_pointer_manager_v1 *relative = nullptr;
  ext_output_image_capture_source_manager_v1 *output_capture = nullptr;
  ext_image_copy_capture_manager_v1 *image_copy = nullptr;
  wl_output *output = nullptr;
  int enters = 0, leaves = 0, motions = 0, presses = 0, releases = 0;
  int locks = 0, unlocks = 0, confines = 0, unconfines = 0;
  int relative_count = 0;
  uint64_t relative_time = 0;
  double dx = 0, dy = 0, raw_x = 0, raw_y = 0;
  uint32_t enter_serial = 0;

  explicit Client(wl_display *display)
      : loop(wl_display_get_event_loop(display)), server(display) {
    int sockets[2];
    require(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) == 0,
            "create socket pair");
    require(wl_client_create(server, sockets[0]), "create server client");
    connection = wl_display_connect_to_fd(sockets[1]);
    require(connection, "connect client");
    registry = wl_display_get_registry(connection);
    static const wl_registry_listener events{
        [](void *data, wl_registry *registry, uint32_t name, const char *type, uint32_t) {
          auto &self = *static_cast<Client *>(data);
          const auto bind = [&](const wl_interface &interface) {
            return wl_registry_bind(registry, name, &interface, 1);
          };
          const std::string_view kind(type);
          if (kind == wl_compositor_interface.name)
            self.compositor = static_cast<wl_compositor *>(bind(wl_compositor_interface));
          else if (kind == wl_shm_interface.name)
            self.shm = static_cast<wl_shm *>(bind(wl_shm_interface));
          else if (kind == wl_seat_interface.name)
            self.seat = static_cast<wl_seat *>(bind(wl_seat_interface));
          else if (kind == xdg_wm_base_interface.name)
            self.shell = static_cast<xdg_wm_base *>(bind(xdg_wm_base_interface));
          else if (kind == zwp_pointer_constraints_v1_interface.name)
            self.constraints = static_cast<zwp_pointer_constraints_v1 *>(bind(zwp_pointer_constraints_v1_interface));
          else if (kind == zwp_relative_pointer_manager_v1_interface.name)
            self.relative = static_cast<zwp_relative_pointer_manager_v1 *>(bind(zwp_relative_pointer_manager_v1_interface));
          else if (kind == ext_output_image_capture_source_manager_v1_interface.name)
            self.output_capture = static_cast<ext_output_image_capture_source_manager_v1 *>(bind(ext_output_image_capture_source_manager_v1_interface));
          else if (kind == ext_image_copy_capture_manager_v1_interface.name)
            self.image_copy = static_cast<ext_image_copy_capture_manager_v1 *>(bind(ext_image_copy_capture_manager_v1_interface));
          else if (kind == wl_output_interface.name && !self.output)
            self.output = static_cast<wl_output *>(bind(wl_output_interface));
        },
        [](void *, wl_registry *, uint32_t) {},
    };
    wl_registry_add_listener(registry, &events, this);
    roundtrip();
    require(compositor && shm && seat && shell && constraints && relative,
            "advertise all required Wayland globals");
    pointer = wl_seat_get_pointer(seat);
    static const wl_pointer_listener pointer_events{
        .enter = [](void *data, wl_pointer *, uint32_t serial, wl_surface *, wl_fixed_t, wl_fixed_t) {
          auto &self = *static_cast<Client *>(data);
          ++self.enters;
          self.enter_serial = serial;
        },
        .leave = [](void *data, wl_pointer *, uint32_t, wl_surface *) {
          ++static_cast<Client *>(data)->leaves;
        },
        .motion = [](void *data, wl_pointer *, uint32_t, wl_fixed_t, wl_fixed_t) {
          ++static_cast<Client *>(data)->motions;
        },
        .button = [](void *data, wl_pointer *, uint32_t, uint32_t, uint32_t, uint32_t state) {
          auto &self = *static_cast<Client *>(data);
          if (state == WL_POINTER_BUTTON_STATE_PRESSED) ++self.presses;
          else ++self.releases;
        },
        .axis = [](void *, wl_pointer *, uint32_t, uint32_t, wl_fixed_t) {},
    };
    wl_pointer_add_listener(pointer, &pointer_events, this);
  }

  ~Client() {
    if (output_capture) ext_output_image_capture_source_manager_v1_destroy(output_capture);
    if (image_copy) ext_image_copy_capture_manager_v1_destroy(image_copy);
    if (output) wl_output_destroy(output);
    zwp_relative_pointer_manager_v1_destroy(relative);
    zwp_pointer_constraints_v1_destroy(constraints);
    xdg_wm_base_destroy(shell);
    wl_pointer_destroy(pointer);
    wl_seat_destroy(seat);
    wl_shm_destroy(shm);
    wl_compositor_destroy(compositor);
    wl_registry_destroy(registry);
    wl_display_disconnect(connection);
  }

  void roundtrip() {
    bool done = false;
    static const wl_callback_listener events{
        [](void *data, wl_callback *callback, uint32_t) {
          *static_cast<bool *>(data) = true;
          wl_callback_destroy(callback);
        },
    };
    wl_callback_add_listener(wl_display_sync(connection), &events, &done);
    for (int i = 0; i < 10 && !done; ++i) {
      require(wl_display_flush(connection) >= 0, "flush client");
      require(wl_event_loop_dispatch(loop, 0) >= 0, "dispatch server");
      wl_display_flush_clients(server);
      pollfd descriptor{wl_display_get_fd(connection), POLLIN, 0};
      if (poll(&descriptor, 1, 50) > 0)
        require(wl_display_dispatch(connection) >= 0, "dispatch client");
    }
    require(done, "complete Wayland roundtrip");
  }
};

struct Window {
  wl_surface *surface;
  xdg_surface *role;
  xdg_toplevel *toplevel;
  wl_buffer *buffer;

  explicit Window(Client &client)
      : surface(wl_compositor_create_surface(client.compositor)),
        role(xdg_wm_base_get_xdg_surface(client.shell, surface)),
        toplevel(xdg_surface_get_toplevel(role)) {
    static const xdg_surface_listener events{
        [](void *, xdg_surface *surface, uint32_t serial) {
          xdg_surface_ack_configure(surface, serial);
        },
    };
    xdg_surface_add_listener(role, &events, nullptr);
    wl_surface_commit(surface);
    client.roundtrip();
    const int fd = memfd_create("silenwm-pointer-test", MFD_CLOEXEC);
    constexpr int width = 300, height = 220, stride = width * 4;
    require(fd >= 0 && ftruncate(fd, stride * height) == 0, "allocate test surface");
    auto *pool = wl_shm_create_pool(client.shm, fd, stride * height);
    close(fd);
    buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    wl_surface_attach(surface, buffer, 0, 0);
    wl_surface_commit(surface);
    client.roundtrip();
  }

  ~Window() {
    wl_buffer_destroy(buffer);
    xdg_toplevel_destroy(toplevel);
    xdg_surface_destroy(role);
    wl_surface_destroy(surface);
  }
};

void test_pointer(silenwm::CompositorImpl &server) {
  const wlr_keyboard_impl keyboard_impl{"silenwm-test", nullptr};
  struct KeyboardFixture {
    wlr_keyboard device{};
    ~KeyboardFixture() { wlr_keyboard_finish(&device); }
  } keyboard;
  wlr_keyboard_init(&keyboard.device, &keyboard_impl, "fixture keyboard");
  server.add_input(&keyboard.device.base);
  static const wlr_pointer_impl pointer_impl{"silenwm-test"};
  struct PointerFixture {
    wlr_pointer device{};
    bool connected = true;
    ~PointerFixture() { if (connected) wlr_pointer_finish(&device); }
  } input;
  auto &device = input.device;
  wlr_pointer_init(&device, &pointer_impl, "fixture pointer");
  server.add_input(&device.base);
  Client client(server.display);
  auto window = std::make_unique<Window>(client);
  require(server.views.size() == 1 && server.views.front()->mapped, "map test window");
  auto *view = server.views.front().get();
  const double x = view->group->node.x + 25;
  const double y = view->group->node.y + 25;
  const auto absolute = [&](double x, double y) {
    wlr_pointer_motion_absolute_event event{&device, 51, x, y};
    wl_signal_emit_mutable(&device.events.motion_absolute, &event);
  };
  const auto motion = [&](double x, double y) {
    wlr_pointer_motion_event event{&device, 52, x, y, x / 2, y / 2};
    wl_signal_emit_mutable(&device.events.motion, &event);
  };
  const auto button = [&](wl_pointer_button_state state, uint32_t code = BTN_RIGHT) {
    wlr_pointer_button_event event{&device, 53, code, state};
    wl_signal_emit_mutable(&device.events.button, &event);
  };
  require(wlr_cursor_warp(server.cursor, nullptr, x, y), "place cursor on window");
  server.process_cursor_motion(50);
  client.roundtrip();
  require(client.enters == 1, "pointer enters mapped client");

  auto *relative = zwp_relative_pointer_manager_v1_get_relative_pointer(client.relative, client.pointer);
  static const zwp_relative_pointer_v1_listener rel_events{
      [](void *data, zwp_relative_pointer_v1 *, uint32_t hi, uint32_t lo,
         wl_fixed_t dx, wl_fixed_t dy, wl_fixed_t raw_x, wl_fixed_t raw_y) {
        auto &self = *static_cast<Client *>(data);
        ++self.relative_count;
        self.relative_time = (uint64_t(hi) << 32) | lo;
        self.dx = wl_fixed_to_double(dx); self.dy = wl_fixed_to_double(dy);
        self.raw_x = wl_fixed_to_double(raw_x); self.raw_y = wl_fixed_to_double(raw_y);
      },
  };
  zwp_relative_pointer_v1_add_listener(relative, &rel_events, &client);

  const auto lock_pointer = [&](uint32_t lifetime, wl_region *region = nullptr) {
    auto *lock = zwp_pointer_constraints_v1_lock_pointer(client.constraints,
        window->surface, client.pointer, region, lifetime);
    static const zwp_locked_pointer_v1_listener lock_events{
        [](void *data, zwp_locked_pointer_v1 *) { ++static_cast<Client *>(data)->locks; },
        [](void *data, zwp_locked_pointer_v1 *) { ++static_cast<Client *>(data)->unlocks; },
    };
    zwp_locked_pointer_v1_add_listener(lock, &lock_events, &client);
    client.roundtrip();
    return lock;
  };
  auto *lock = lock_pointer(ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
  require(client.locks == 1 && server.constraint_active, "activate persistent lock");
  wl_pointer_set_cursor(client.pointer, client.enter_serial, nullptr, 0, 0);
  client.roundtrip();
  require(server.client_cursor, "accept focused client's hidden cursor");
  const auto motions = client.motions;
  button(WL_POINTER_BUTTON_STATE_PRESSED);
  absolute(1, 1);
  motion(2000, -180);
  client.roundtrip();
  require(server.cursor->x == x && server.cursor->y == y && client.motions == motions &&
          client.leaves == 0 && client.presses == 1, "locked cursor and focus stay put");
  require(client.relative_count == 1 && client.relative_time == 52000 &&
          client.dx == 2000 && client.dy == -180 && client.raw_x == 1000 &&
          client.raw_y == -90, "locked client receives timestamps and both delta pairs");
  button(WL_POINTER_BUTTON_STATE_RELEASED);
  client.roundtrip();
  require(client.releases == 1, "locked client receives button release");

  const auto send_key = [&](uint32_t key, wl_keyboard_key_state state) {
    wlr_keyboard_key_event event{54, key, true, state};
    wlr_keyboard_notify_key(&keyboard.device, &event);
  };
  for (const auto key : {KEY_LEFTMETA, KEY_LEFTSHIFT, KEY_S})
    send_key(key, WL_KEYBOARD_KEY_STATE_PRESSED);
  require(server.capture_overlay, "default screenshot shortcut starts selection during lock");
  for (const auto key : {KEY_S, KEY_LEFTSHIFT, KEY_LEFTMETA})
    send_key(key, WL_KEYBOARD_KEY_STATE_RELEASED);
  client.roundtrip();
  require(client.unlocks == 1 && !server.constraint_active, "screenshot suspends lock");
  motion(4, 0);
  client.roundtrip();
  require(client.relative_count == 1 && server.cursor->x == x + 4, "overlay owns motion");
  const auto screenshot_serial = server.screenshot_serial;
  button(WL_POINTER_BUTTON_STATE_PRESSED, BTN_LEFT);
  motion(20, 18);
  button(WL_POINTER_BUTTON_STATE_RELEASED, BTN_LEFT);
  client.roundtrip();
  require(!server.capture_overlay && server.screenshot_serial == screenshot_serial + 1 &&
          server.seat->selection_source, "screenshot shortcut captures a selected area into the clipboard");
  require(client.locks == 2, "persistent lock resumes after screenshot");
  server.focus_workspace(server.outputs.front().get(), 1);
  client.roundtrip();
  require(client.unlocks == 2 && !server.constraint_active, "workspace deactivates lock");
  server.focus_workspace(server.outputs.front().get(), 0);
  server.process_cursor_motion(56);
  client.roundtrip();
  require(client.locks == 3, "persistent lock reactivates on return");
  zwp_locked_pointer_v1_set_cursor_position_hint(lock, wl_fixed_from_int(40), wl_fixed_from_int(38));
  wl_surface_commit(window->surface);
  client.roundtrip();
  zwp_locked_pointer_v1_destroy(lock);
  client.roundtrip();
  require(!server.constraint_active && server.cursor->x == x + 15 &&
          server.cursor->y == y + 13, "client unlock applies committed surface-local hint");

  auto *region = wl_compositor_create_region(client.compositor);
  wl_region_add(region, 35, 30, 50, 50);
  auto *confine = zwp_pointer_constraints_v1_confine_pointer(client.constraints,
      window->surface, client.pointer, region, ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
  wl_region_destroy(region);
  static const zwp_confined_pointer_v1_listener confine_events{
      [](void *data, zwp_confined_pointer_v1 *) { ++static_cast<Client *>(data)->confines; },
      [](void *data, zwp_confined_pointer_v1 *) { ++static_cast<Client *>(data)->unconfines; },
  };
  zwp_confined_pointer_v1_add_listener(confine, &confine_events, &client);
  client.roundtrip();
  motion(300, 0);
  absolute(0, 0);
  client.roundtrip();
  require(client.confines == 1 && server.cursor->x >= x + 10 && server.cursor->x < x + 60 &&
          server.cursor->y >= y + 5 && server.cursor->y < y + 55,
          "relative and absolute motion stay within the local region");
  region = wl_compositor_create_region(client.compositor);
  wl_region_add(region, 90, 90, 20, 20);
  zwp_confined_pointer_v1_set_region(confine, region);
  wl_region_destroy(region);
  wl_surface_commit(window->surface);
  client.roundtrip();
  require(server.cursor->x >= x + 65 && server.cursor->y >= y + 65 &&
          server.constraint_active, "committed region moves confined cursor to the new region");

  server.toggle_floating(view);
  server.begin_interactive(view, silenwm::detail::CursorMode::Move, 0);
  client.roundtrip();
  require(client.unconfines == 1 && !server.constraint_active, "compositor grab suspends confinement");
  server.reset_cursor_mode();
  require(wlr_cursor_warp(server.cursor, nullptr, view->group->node.x + 100,
                          view->group->node.y + 100), "place pointer in the updated confinement region");
  server.process_cursor_motion(57);
  client.roundtrip();
  require(client.confines == 2, "confinement resumes after a move grab");
  const int previous_width = view->target.width;
  server.begin_interactive(view, silenwm::detail::CursorMode::Resize, WLR_EDGE_RIGHT);
  motion(24, 0);
  client.roundtrip();
  require(client.unconfines == 2 && !server.constraint_active &&
          view->target.width == previous_width + 24, "interactive resize suspends confinement and applies motion");
  server.reset_cursor_mode();
  zwp_confined_pointer_v1_destroy(confine);
  client.roundtrip();
  const auto origin_x = view->group->node.x + 25;
  const auto origin_y = view->group->node.y + 25;
  require(wlr_cursor_warp(server.cursor, nullptr, origin_x, origin_y), "place pointer inside floating window");
  server.process_cursor_motion(57);
  client.roundtrip();
  auto *once = lock_pointer(ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_ONESHOT);
  server.focus_workspace(server.outputs.front().get(), 1);
  server.focus_workspace(server.outputs.front().get(), 0);
  server.process_cursor_motion(58);
  client.roundtrip();
  require(client.locks == 4 && client.unlocks == 3 && !server.constraint_active,
          "oneshot constraint becomes inert on deactivation");
  zwp_locked_pointer_v1_destroy(once);

  button(WL_POINTER_BUTTON_STATE_PRESSED);
  absolute(0, 0);
  client.roundtrip();
  require(server.seat->pointer_state.focused_surface && client.presses == 2,
          "implicit button grab preserves pointer focus across the window edge");
  wlr_pointer_finish(&device);
  input.connected = false;
  client.roundtrip();
  require(client.releases == 2 && !server.seat->pointer_state.button_count,
          "pointer removal releases held buttons");
  require(wlr_cursor_warp(server.cursor, nullptr, origin_x, origin_y), "restore pointer for teardown");
  server.process_cursor_motion(59);
  client.roundtrip();
  lock = lock_pointer(ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
  window.reset();
  client.roundtrip();
  require(!server.constraint_active && !server.pointer_constraint && server.views.empty(),
          "surface destruction detaches an active constraint");
  zwp_locked_pointer_v1_destroy(lock);
  zwp_relative_pointer_v1_destroy(relative);
  client.roundtrip();
}

void test_image_copy(silenwm::CompositorImpl &server) {
  Client client(server.display);
  require(client.output_capture && client.image_copy && client.output, "advertise standard output capture");
  auto *source = ext_output_image_capture_source_manager_v1_create_source(client.output_capture, client.output);
  auto *session = ext_image_copy_capture_manager_v1_create_session(client.image_copy, source, 0);
  struct Capture {
    uint32_t width = 0, height = 0, format = 0;
    bool constraints_ready = false, format_ready = false, frame_ready = false, failed = false;
  } capture;
  static const ext_image_copy_capture_session_v1_listener sessions{
      [](void *data, ext_image_copy_capture_session_v1 *, uint32_t width, uint32_t height) {
        auto &result = *static_cast<Capture *>(data);
        result.width = width;
        result.height = height;
      },
      [](void *data, ext_image_copy_capture_session_v1 *, uint32_t format) {
        auto &result = *static_cast<Capture *>(data);
        if (format == WL_SHM_FORMAT_XRGB8888 || format == WL_SHM_FORMAT_ARGB8888) {
          result.format = format;
          result.format_ready = true;
        }
      },
      [](void *, ext_image_copy_capture_session_v1 *, wl_array *) {},
      [](void *, ext_image_copy_capture_session_v1 *, uint32_t, wl_array *) {},
      [](void *data, ext_image_copy_capture_session_v1 *) { static_cast<Capture *>(data)->constraints_ready = true; },
      [](void *data, ext_image_copy_capture_session_v1 *) { static_cast<Capture *>(data)->failed = true; },
  };
  ext_image_copy_capture_session_v1_add_listener(session, &sessions, &capture);
  client.roundtrip();
  require(capture.constraints_ready && capture.format_ready && capture.width && capture.height,
          "receive shm buffer constraints for an output capture");
  const int stride = static_cast<int>(capture.width * 4);
  const int size = stride * static_cast<int>(capture.height);
  const int fd = memfd_create("silenwm-image-copy-test", MFD_CLOEXEC);
  require(fd >= 0 && ftruncate(fd, size) == 0, "allocate capture buffer");
  auto *pixels = static_cast<uint32_t *>(mmap(nullptr, size, PROT_READ, MAP_SHARED, fd, 0));
  require(pixels != MAP_FAILED, "map capture pixels");
  auto *pool = wl_shm_create_pool(client.shm, fd, size);
  close(fd);
  auto *buffer = wl_shm_pool_create_buffer(pool, 0, capture.width, capture.height, stride, capture.format);
  wl_shm_pool_destroy(pool);
  auto *frame = ext_image_copy_capture_session_v1_create_frame(session);
  static const ext_image_copy_capture_frame_v1_listener frames{
      [](void *, ext_image_copy_capture_frame_v1 *, uint32_t) {},
      [](void *, ext_image_copy_capture_frame_v1 *, int32_t, int32_t, int32_t, int32_t) {},
      [](void *, ext_image_copy_capture_frame_v1 *, uint32_t, uint32_t, uint32_t) {},
      [](void *data, ext_image_copy_capture_frame_v1 *) { static_cast<Capture *>(data)->frame_ready = true; },
      [](void *data, ext_image_copy_capture_frame_v1 *, uint32_t) { static_cast<Capture *>(data)->failed = true; },
  };
  ext_image_copy_capture_frame_v1_add_listener(frame, &frames, &capture);
  ext_image_copy_capture_frame_v1_attach_buffer(frame, buffer);
  ext_image_copy_capture_frame_v1_damage_buffer(frame, 0, 0, capture.width, capture.height);
  ext_image_copy_capture_frame_v1_capture(frame);
  for (int i = 0; i < 20 && !capture.frame_ready && !capture.failed; ++i) {
    client.roundtrip();
    wl_event_loop_dispatch(client.loop, 17);
  }
  const uint32_t pixel = pixels[capture.width * (capture.height / 2) + capture.width / 2];
  munmap(pixels, size);
  ext_image_copy_capture_frame_v1_destroy(frame);
  ext_image_copy_capture_session_v1_destroy(session);
  ext_image_capture_source_v1_destroy(source);
  wl_buffer_destroy(buffer);
  client.roundtrip();
  require(capture.frame_ready && !capture.failed && (pixel & 0x00ffffff) == 0x224466,
          "capture the actual output color through ext-image-copy-capture");
}

struct TestOutput {
  wlr_output output{};
  wlr_output_mode preferred{.width = 1920, .height = 1080, .refresh = 60000, .preferred = true};
  wlr_output_mode fast{.width = 1920, .height = 1080, .refresh = 179982};
  bool reject_next_mode_commit = false;

  TestOutput(silenwm::CompositorImpl &server, const char *name, bool with_fast_mode) {
    static const wlr_output_impl implementation{
        .test = [](wlr_output *, const wlr_output_state *state) {
          return !(state->committed & WLR_OUTPUT_STATE_MODE) ||
                 state->mode_type == WLR_OUTPUT_STATE_MODE_FIXED;
        },
        .commit = [](wlr_output *output, const wlr_output_state *state) {
          auto &self = *static_cast<TestOutput *>(output->data);
          if (state->committed & WLR_OUTPUT_STATE_MODE &&
              std::exchange(self.reject_next_mode_commit, false))
            return false;
          if (state->committed & WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED)
            output->adaptive_sync_status = state->adaptive_sync_enabled
                ? WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED : WLR_OUTPUT_ADAPTIVE_SYNC_DISABLED;
          return true;
        },
    };
    wlr_output_state initial;
    wlr_output_state_init(&initial);
    wlr_output_init(&output, server.outputs.front()->wlr_output->backend,
                    &implementation, wl_display_get_event_loop(server.display), &initial);
    wlr_output_state_finish(&initial);
    wlr_output_set_name(&output, name);
    output.data = this;
    output.make = strdup("SilenWM test");
    output.model = strdup("Monitor");
    output.serial = strdup("0123456789");
    output.adaptive_sync_supported = true;
    wl_list_insert(output.modes.prev, &preferred.link);
    if (with_fast_mode)
      wl_list_insert(output.modes.prev, &fast.link);
    server.add_output(&output);
  }

  ~TestOutput() { wlr_output_finish(&output); }
};

void test_display(silenwm::CompositorImpl &server) {
  const auto request = [](int refresh) {
    Json::Value result;
    result["output"] = "mock-DP-1";
    result["scale"] = 1.25;
    result["x"] = 1280;
    result["y"] = -50;
    result["transform"] = static_cast<int>(WL_OUTPUT_TRANSFORM_90);
    result["adaptive_sync"] = true;
    result["mode"]["width"] = 1920;
    result["mode"]["height"] = 1080;
    result["mode"]["refresh_mhz"] = refresh;
    return result;
  };
  {
    TestOutput mock(server, "mock-DP-1", true);
    require(server.outputs.size() == 2 && mock.output.current_mode == &mock.preferred,
            "initialize a second display at its preferred mode");
    std::string error;
    require(!server.try_display(request(180000), error), "reject an unadvertised refresh rate");
    error.clear();
    require(server.try_display(request(179982), error) && mock.output.current_mode == &mock.fast,
            "test the exact advertised fractional refresh rate");
    require(server.config().monitors.rules.empty(), "trial remains unpersisted");
    require(server.finish_display(false, error) && mock.output.current_mode == &mock.preferred,
            "revert restores the original mode");
    mock.reject_next_mode_commit = true;
    require(!server.try_display(request(179982), error) && !server.display_trial &&
            mock.output.current_mode == &mock.preferred, "failed mode commits leave the current mode active");
    error.clear();
    require(server.try_display(request(179982), error) &&
            server.finish_display(true, error), "confirm and persist mode");
  }
  require(server.config_manager.reload(), "read the persisted monitor rule");
  {
    TestOutput moved(server, "mock-DP-2", true);
    const auto *layout = wlr_output_layout_get(server.output_layout, &moved.output);
    require(moved.output.current_mode == &moved.fast && moved.output.refresh == 179982 &&
            moved.output.scale == 1.25f && moved.output.transform == WL_OUTPUT_TRANSFORM_90 &&
            moved.output.adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED &&
            layout && layout->x == 1280 && layout->y == -50,
            "restore confirmed mode and geometry after reconnecting to a new connector");
  }
  {
    TestOutput missing(server, "mock-DP-2", false);
    require(missing.output.current_mode == &missing.preferred && missing.output.refresh == 60000,
            "fall back to the preferred mode when the saved refresh is unavailable");
  }
}

} // namespace

int main() {
  setenv("WLR_BACKENDS", "headless", 1);
  setenv("WLR_HEADLESS_OUTPUTS", "1", 1);
  setenv("WLR_RENDERER", "pixman", 1);
  setenv("SILENWM_DISABLE_XWAYLAND", "1", 1);
  char path[] = "/tmp/silenwm-compositor-test-XXXXXX";
  const auto *directory = mkdtemp(path);
  if (!directory) return 1;
  const auto config = std::filesystem::path(directory) / "config.toml";
  std::ofstream(config) << "[startup]\napplications = []\n[appearance]\nbackground = \"#224466\"\n";
  int result = 0;
  try {
    silenwm::ConfigManager settings;
    require(settings.load_from(config), "read the isolated fixture config");
    silenwm::Compositor owner(settings);
    silenwm::CompositorImpl server(settings, owner);
    server.rebuild_bindings();
    require(server.init(false) && server.outputs.size() == 1, "initialize headless compositor");
    test_pointer(server);
    test_image_copy(server);
    test_display(server);
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    result = 1;
  }
  std::filesystem::remove_all(directory);
  return result;
}
