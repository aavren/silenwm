# SilenWM v1.0 release readiness

**Status** · Release candidate. Public deployment still requires the standalone hardware checks and a project-owner licensing decision. No remote release or package was published.

| Reported issue | Classification | Cause and correction | Evidence |
| --- | --- | --- | --- |
| Settings changes fail to reach the running desktop | Fixed but awaiting hardware verification | Parsing an IPC edit lost the valid-state flag. The panel reread TOML separately and could miss accepted state. The compositor now publishes valid committed settings, applies the effective differences and the shell consumes that snapshot. Settings processes committed state before replies and restores controls on rejection. Animation precedence and font-size choices now match the backend. | The graphical test changes panel height and measures the live exclusive zone, then checks that a rejected screenshot preference restores the control. Automated tests cover atomic persistence, snapshot decoding and a rejected write. Logout and session restore, live libinput controls and physical display changes remain to be checked. |
| Panel falsely appears muted | Fixed but awaiting hardware verification | Independent volume and mute subprocesses could combine different default-output states during playback changes or device switches. The panel now resolves the selected sink and reads its volume and mute together, with event-driven refresh. The parser is shared with the audio menu and Settings. | Tests cover averaged multichannel volume and muted, zero, low, medium, high and unavailable display states. The exact state during the original hardware incident was unavailable. |
| Floating windows appear beneath tiles | Fixed but awaiting hardware verification | Tiled and floating windows shared a scene layer. XWayland also cached title and class before clients supplied them, so some floating rules could never match. Dedicated scene layers, X11 metadata listeners and coordinated transient movement correct these paths. | Real GTK windows passed rule-based floating, fullscreen transient stacking and workspace movement over both Wayland and XWayland. Physical XWayland acceleration and placement across multiple monitors still need checking. |
| OBS cannot record | Fixed but awaiting hardware verification | The compositor offered legacy screencopy, while the installation lacked SilenWM portal routing and its runtime package checks. The session now exports its D-Bus activation environment before starting the shell, publishes legacy and current monitor capture protocols, and installs the wlr/GTK routing. | The nested probe read repeated screencopy pixels at fractional scale and on two outputs. An isolated real portal started a monitor stream and returned a restricted PipeWire FD. The consumer read three known 1280×720 frames after synthetic background changes and closed the session. The fixture selects only its artificial monitor. Interactive chooser, native and Flatpak OBS, Firefox, Chromium and Discord need standalone checks. Window sharing is unavailable. |
| Some applications lag | Partially fixed | The compositor repeatedly configured unchanged geometry and restarted unchanged motion. The renderer lacked presentation and viewporter support, scene DMA-BUF feedback and capability-gated explicit synchronization. These paths now use wlroots support. Application-specific or GPU-specific causes are unconfirmed. | Automated and nested Pixman tests passed. No physical GPU throughput, high-refresh, video playback or affected application comparisons are available. |
| About is inadequate | Fixed and verified | The previous page concatenated a short text report. About now has branded sections, aligned fields, project links, asynchronous hardware and backend checks and curated clipboard diagnostics. | The offscreen Qt test opens About, invokes Copy System Information and checks runtime renderer and capture fields while excluding the IPC path. Live GPU model and portal status still depend on the machine. |
| Deployment preparation | Partially fixed | Added a single CMake version, a Release-first workflow, sanitizer option, CI, staged artifacts, portal dependency checks, issue templates and release documentation. Removed 135 legacy files outside the active CMake build graph after checking the compiler database and Ninja dependencies. | Build, staging, reinstall, safe uninstall, repository-backed dependency discovery and a staged nested launch from outside the repository were exercised on Silen Linux. Clean privileged installation and physical display-manager startup remain unverified. CI was prepared locally. No SilenWM license is declared in the checkout or Git history reviewed. Public artifacts and native RPM, Arch and Debian package publication require licensing and validation. |

## Code map

- Settings and IPC · `src/common/config.cpp`, `src/common/settings.cpp`, `src/core/compositor.cpp`, `src/shell/ipc_client.cpp`, `src/panel/main.cpp`, `src/settings/settings_window.cpp`, `src/settings/desktop_pages.cpp`.
- Audio · `src/shell/audio.cpp`, `src/panel/status.cpp`, `src/panel/panel.cpp`, `src/panel/system_menus.cpp`, `src/settings/service_pages.cpp`.
- Stacking, render and capture · `src/core/compositor.cpp`, `tests/transient-fixture.py`, `tests/screencopy.cpp`, `tests/portal-smoke.py`.
- About and release version · `src/settings/about.cpp`, `cmake/version.hpp.in`, `CMakeLists.txt`, `src/main.cpp`, `src/ipc/silenctl.cpp`.
- Install and session · `scripts/silen-session`, `scripts/silen-autostart`, `scripts/install-session.sh`, `scripts/dependencies/`, `config/silenwm-portals.conf`, `scripts/release-artifacts.sh` and `.github/workflows/build.yml`.

## Verification environment and measurements

Silen Linux 1.5, Fedora 45 package base, x86-64, Linux 7.2.11, wlroots 0.20.2 and Qt 6.11.2. GCC 16.2.1 Release and Debug completed six CTest suites each. Clang 23.1.6 Debug with AddressSanitizer and UndefinedBehaviorSanitizer passed six suites with leak checking disabled because the managed test sandbox blocks LeakSanitizer's process inspection. The first LeakSanitizer run failed on that environment restriction. The tests used real Kitty, GTK3 fixture windows, installed Nocturne and native Qt controls in isolated runtimes. Full dependency installation and graphical package compatibility on additional distribution families were outside this verification.

Five-second nested Pixman idle measurements on the same host showed the baseline at 0.00% CPU and 20.6 MiB RSS for the compositor and 0.00% CPU and 38.0 MiB RSS for the panel. The latest full smoke test measured 0.00% and 20.4 MiB for the compositor and 0.00% and 38.3 MiB for the panel. Another run measured 0.40% and 39.0 MiB for the panel. These brief observations are too coarse to establish a performance trend or physical GPU responsiveness.

Fedora 45 repositories resolved the portal and chooser packages. Signed RPMs were extracted under a temporary prefix. Portal tests used xdg-desktop-portal 1.22.1, xdg-desktop-portal-wlr 0.9.0, PipeWire 1.6.9 and WirePlumber 0.5.18. The backend first failed when the activation script supplied an empty `WAYLAND_SOCKET`. The script now excludes that inherited-fd variable. The frame probe generates real damage, limits its buffer use and validates expected pixel colors. It received three 1280×720 headless frames and three 1234×662 nested frames using the staged installation's portal routing. [Upstream portal configuration](https://github.com/emersion/xdg-desktop-portal-wlr#running) · [PipeWire portal permission model](https://flatpak.github.io/xdg-desktop-portal/docs/pipewire.html)

## Reproduce

```sh
just build
just test
just run
SILENWM_DRY_RUN=1 just install
just install
just uninstall

python3 tests/session-smoke.py build-dev --backend wayland --shell --idle \
  --client 'kitty -o linux_display_server=wayland -o allow_remote_control=no'
python3 tests/portal-smoke.py build-dev
scripts/release-artifacts.sh build-dev dist
(cd dist && sha256sum -c silenwm-1.0.0-SHA256SUMS)
```

The optional portal test requires the service executables, PyGObject, GStreamer with the PipeWire plugin, D-Bus, PipeWire, WirePlumber and a writable private runtime. Use `--runtime-prefix` for the verified binaries and libraries from an extracted distribution package set. It uses a synthetic output by default.

Generated local review artifacts are a source archive, a staged x86-64 installation archive and a SHA-256 manifest. The staged archive uses the build environment's ABI and excludes Nocturne, which remains an independent installation. See the [installation guide](installation.md), [troubleshooting guide](troubleshooting.md) and [hardware checklist](hardware-checklist.md) for the next release verification.
