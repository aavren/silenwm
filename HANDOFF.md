# SilenWM Phase 4 handoff

The active compositor target is `src/core/compositor.cpp` with `src/core/ipc.cpp`, the active tiler is `src/core/tiling.cpp`, and the CLI is `src/ipc/silenctl.cpp`. Follow the root CMake target graph to see linked code. Older backend, split core, protocol, layout, panel widget and Settings page prototypes outside that graph remain in the repository. The Rust archive remains local and independent of the build.

## Architecture and fixes

- `silen-session` is shared by the display manager and development runner. The compositor starts the managed panel after backend and socket initialization, tracks child processes through SIGCHLD, and restarts the shell after a crash. A settings or startup application list no longer controls whether the managed shell starts.
- The panel, dock, launcher, system menus and native Settings use the same palette and typography. The dock pulsar is based on the installed Silen Linux Welcome identity and the palette follows the requested tokens. Website screenshots were unavailable in the workspace.
- Settings updates validate a typed patch against the effective TOML configuration. A same-user file lock serializes changes. Updates preserve unrelated TOML values and atomically replace the file before publishing accepted values. External edits are watched with inotify. TOML formatting and comments may be normalized during a settings write.
- Wallpaper runs inside the existing shell process with one input-transparent background surface per selected output. Image decoding and thumbnail generation run off the Qt GUI thread. Background placement is independent of panel and dock reservations.
- Display trials use real backend mode, scale, orientation and position data. Changes are tested with wlroots and committed temporarily. Keep persists a monitor rule, and failure or timeout attempts rollback. Physical enable/disable and primary designation remain unsupported.
- The audit addressed desktop startup duplication, idle child polling, unsafe child-side environment setup, layer placement, workspace count changes, output reassignment and view animation during unmap. Configured floating layout now affects new windows. Directional keyboard resizing is available for floating windows and the master split.
- Nested sessions receive the child Wayland address and restrict host-wide service changes. Network credentials go through a volatile NetworkManager D-Bus profile. Disabled or masked XDG startup entries are respected.

## Verification

Run the development and staging checks in [README](README.md) and [Installation](docs/installation.md). The baseline build passed all three existing CTest suites. The Phase 4 clean build and `just test` passed all five suites, covering tiling, settings, installation, application discovery and panel models. The settings tests cover validation, atomic persistence, unrelated configuration, shortcut conflicts and wallpaper fallback. The installation tests stage and uninstall a second installation and check package mapping and XDG autostart fixtures.

The nested smoke test exercises the managed panel and dock, launcher, Silen Settings, two XDG clients, live settings, display trials, wallpaper layers and session teardown. The final nested run passed with two Kitty clients, a timeout-driven display rollback and a wallpaper restored on two outputs after restarting. Both staged installation and staged uninstall passed. An earlier smoke run reached the Kitty close-confirmation prompt. The harness now disables that prompt for its Kitty test clients. Interactive keyboard recording and pointer actions, display manager login, physical DRM outputs and service authorization remain manual verification tasks.

Five-second idle samples on Silen Linux 1.5 with wlroots 0.20.2, Qt 6.11.2, Linux 7.2.11, Intel i7-7700K and nested Wayland/Pixman. The first sample measured **1.40% of one CPU core and 22.3 MiB RSS** for the compositor and **0.20% and 40.9 MiB RSS** for the panel process. The final sample measured **0.00% and 19.8 MiB RSS** for the compositor and **0.00% and 41.3 MiB RSS** for the panel process. These samples preceded wallpaper selection and reflect the measurement resolution and this machine's Debug build.

The ASan and UBSan build could not link because the host is missing the sanitizer runtimes. The Qt WebP plugin is also absent on this host. PNG rendering and fallback were verified, and WebP decoding remains unverified locally. The automatic dependency check detects the missing runtime plugin.
