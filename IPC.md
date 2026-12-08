# SilenWM IPC

The compositor listens on `$XDG_RUNTIME_DIR/silenwm-ipc-<PID>.sock`. The runtime directory must belong to the current user with mode `0700`. The socket uses mode `0600` and checks peer credentials. The session exports `SILENWM_SOCKET` to child applications. `silenctl` selects `--socket PATH`, then `SILENWM_SOCKET`, then a unique runtime socket.

The Unix stream carries newline-delimited JSON. Keep request lines under 16 KiB. A connection receives a state snapshot immediately. State updates can arrive between requests and their replies, so keep one request outstanding per connection. Clients that queue more than 1 MiB of outgoing data are disconnected.

State snapshots include version, Git revision, wlroots version, backend, renderer, valid configuration status, typed settings, outputs, workspaces, windows, mapped layer surfaces and libinput capability flags. Window identifiers are process-local. Workspace indices are zero-based and per-output. Window and layer coordinates are logical pixels. Output modes give physical dimensions and refresh in millihertz. Output `width` and `height` describe the usable logical rectangle after reservations.

| Wire command | Arguments | CLI |
| --- | --- | --- |
| `get_state` | | `silenctl state` |
| `get_settings` | | `silenctl settings` |
| `set_settings` | Typed nested object `changes` grouped by settings section | `silenctl set-settings '{"panel":{"height":32}}'` |
| `focus_window`, `close_window`, `toggle_floating`, `toggle_fullscreen` | Integer `id` | Corresponding hyphenated command with ID |
| `focus_workspace` | Integer `index`, optional output name `output` | `silenctl focus-workspace INDEX [OUTPUT]` |
| `move_window_to_workspace` | Integer `id` and `index` | `silenctl move-window-to-workspace ID INDEX` |
| `open_launcher` | | `silenctl open-launcher` |
| `open_switcher` | | `silenctl open-switcher` |
| `screenshot` | `mode` is `region`, `monitor`, `all`, `window`, or `cancel` | `silenctl screenshot MODE` |
| `identify_outputs` | | |
| `launch` | String `exec` | `silenctl launch 'COMMAND'` |
| `try_display` | `output`, `scale`, `x`, `y`, `transform`, optional `mode` object with `width`, `height`, `refresh_mhz`, plus optional `adaptive_sync` when supported | |
| `confirm_display`, `revert_display` | | |
| `record_shortcut` | Boolean `active`. Temporarily suspends global shortcuts with Silen Settings focused. | |
| `reload_config` | | `silenctl reload-config` |
| `quit` | | `silenctl quit` |

Control replies contain `ok` and an `error` on failure. `set_settings` applies a single validated patch or rejects it as a whole. Lists and maps supplied as field values replace that field. Persistence is complete before the accepted configuration is broadcast. `get_settings` returns the effective typed values, including defaults. The appearance section uses absolute wallpaper paths inside `~/Pictures/Wallpapers/`. An empty global path selects the solid fallback. To remove an output override, omit that output from the replacement `output_wallpapers` map.

Display trials accept one active output at a time and expire after 15 seconds. Only advertised modes with a restorable previous mode are available for runtime mode changes. Enable/disable is outside the trial API. `confirm_display` writes the accepted setup as a named monitor rule and `revert_display` restores the previous settings.

`launch` runs commands as the session user through `/bin/sh -c`, with the current SilenWM environment. Its reply reports process startup, and the child's eventual exit status is independent of the reply. Settings requests never execute command text while validating keyboard shortcuts.

The state exposes `screenshot_selecting` for interactive capture and increments `screenshot_serial` after a successful capture. Image data is transferred through the Wayland clipboard as `image/png`, outside the JSON IPC stream. Snapshot windows have a `manageable` flag. Dock and switcher clients use it to exclude Nocturne and XWayland override-redirect surfaces.

## v1.0 state changes

The initial state and change broadcasts carry the compositor's accepted typed `settings` snapshot. The shell applies this snapshot without independently rereading TOML. An accepted edit preserves `config_valid`. If validation or the atomic write fails, the request returns an error and the prior settings remain active.

State includes `wayland_socket`, `build_type`, `xwayland`, `screencopy` and `image_copy_capture`. Window records include `scene_layer` with values `tiled`, `floating`, `dialog`, `fullscreen`, `fullscreen_dialog` or `overlay`. The capture fields indicate protocol availability. Application recording also depends on the portal, PipeWire and user consent.

`pointers` lists the detected libinput devices and their capabilities. Entries in `pointer_state` use the same order and report the active acceleration profile, speed when supported, and actual touchpad enablement. The settings snapshot records the configured preferences for future devices.
