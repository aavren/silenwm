# SilenWM handoff

## v1.0 release candidate

The stabilization work is summarized in the [release readiness report](docs/release-readiness.md). Use the [standalone hardware checklist](docs/hardware-checklist.md) before approving publication. The Phase 4.1 notes below record the previous baseline.

The active compositor is the root CMake target built from `src/core/compositor.cpp`, `src/core/ipc.cpp` and `src/core/screenshot.cpp`. The tiler remains in `src/core/tiling.cpp`. Native shell components share `src/shell`. The unused split implementations were removed from the working tree for v1.0. The ignored local Rust archive is outside the build and is preserved. Historical dock pin preferences and user files are preserved.

## Changes

- `silen-session` still supervises one native shell process. Nocturne is launched on demand from the compositor with **Super+Space**. **Super+Tab** opens the repurposed native window switcher. The Nocturne rule excludes its toplevel from tiling and task lists, and restores focus after dismissal.
- The dock follows manageable windows, groups by application, and gives up its reservation when the final window closes. It offers per-window focus and close actions. Output scope, opacity, spacing, indicators, auto-hide and reservations are configurable.
- Region screenshots use compositor scene rectangles and input handling. The overlay is destroyed before output readback. The compositor transforms output pixels into the requested geometry, encodes PNG, and retains clipboard ownership. Data is served with bounded, nonblocking Wayland clipboard transfers. File export uses unique names and user-only permissions.
- Settings now includes a searchable sidebar, separate Style and Wallpaper pages, theme presets and theme file management, portable preference import and export, monitor arrangement and identification, adaptive-sync trials, validated application rules, more workspace and libinput controls, startup delays, Nocturne preferences, screenshot destinations, and service pages for Bluetooth and notifications. The audio and network pages use real service data for card profiles, playback streams and IP information.
- DNF, APT, Pacman, Zypper, XBPS, APK and Portage selection and package resolution are modular. NixOS is routed to a declarative environment. Nocturne is verified against the pinned source revision and built with its lockfile when a compatible executable is absent. The installer supports a dry run, an advanced dependency skip, staging and manifest uninstall.
- Replaced periodic network status refresh with NetworkManager event monitoring while the settings page is open. Theme-only changes update existing shell objects. Actual compositor state drives output geometry, wallpaper placement and dock lifecycle.

## Verification

The starting tree built cleanly and passed five suites. The Phase 4.1 clean Ninja build passed six suites covering tiling, screenshot geometry and PNG encoding, settings, installation, application discovery and panel models. Installation coverage includes package-manager mapping fixtures, Nocturne executable detection and reuse, and staged install and uninstall.

The nested Wayland smoke test passed with two Kitty windows. It exercised shell startup and recovery, a hidden empty dock, real app grouping, the GTK3 fixture with Nocturne's upstream ID, repeated launcher dismissal and focus restoration, live settings and wallpaper, output identification, confirmation timeout, and wallpaper persistence across a dual-output restart. The screenshot test cancelled a selection, captured the monitor, read a PNG via `wl-paste`, and compared actual wallpaper pixels. It checked the native pixel dimensions at fractional scale and the width of a two-output capture. The initial GTK run exposed the executable-name fallback app ID in a session without D-Bus. The compositor now scopes that fallback to the child it launched.

The five-second idle sample measured 0.00% CPU at the sample's resolution and 20.5 MiB RSS for the compositor, and 0.00% and 38.3 MiB RSS for the shell. The environment was Silen Linux 1.5, GCC 16.2.1, wlroots 0.20.2, Qt 6.11.2, Linux 7.2.11 and a nested Wayland/Pixman Debug build. The sample preceded wallpaper selection.

GitHub's remote HEAD matched the inspected Nocturne checkout and pinned revision. The host's DNF needed a release version before it could resolve its repositories. Passing the derivative's `VERSION_ID=45` resolved Rust, Cargo and GTK3 development package candidates. Downloading their dependency closure stopped at an RPM database permission error, including on the approved retry. The full upstream build and its application activation remain unverified. No system package transaction was performed.

## Remaining checks

- Launch real Nocturne in a completed installation, send the actual shortcut, choose an application, and verify that it starts on the SilenWM display. The GTK fixture covers the compositor contract.
- Drag and cancel screenshot regions interactively, including across different fractional scales and with a fullscreen window. Test DRM renderer readback and destination application paste.
- Verify display-manager startup, physical output hotplug and adaptive sync, device-specific libinput behavior, Bluetooth and NetworkManager authorization, notification interoperability, and native audio profile changes.
- Build with ASan and UBSan on a system with their runtime libraries. This host's compiler linker scripts refer to missing shared runtimes.
- Output enablement and primary designation, dynamic workspaces, individual input-device profiles, advanced saved network profile management, notification app policies, and idle or lock policy still require backend work.

See the [README](README.md), [Nocturne integration](docs/nocturne.md), [installation guide](docs/installation.md), [dependency guide](docs/dependencies.md), [Settings guide](docs/settings.md), and [IPC reference](IPC.md).
