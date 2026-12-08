# SilenWM v1.0 verification

All runtime tests used isolated runtime directories, configuration files and process groups. Nested tests connected to the existing Wayland display only as clients. The portal test used its own D-Bus and PipeWire instances. The host desktop was left running and no packages were installed on the host.

Tests ran on Fedora-derived Silen Linux 45 with Linux 7.2.11, wlroots 0.20.2, Qt 6.11.2, libinput 1.32.0, GCC 16.2.1, and Clang 23.1.6. Headless and nested runs used Pixman.

## Passed

| Verification | Evidence |
| --- | --- |
| GCC Debug build and CTest | Seven suites cover tiling, screenshot geometry and encoding, compositor protocols and output state, Settings, staged installation, application discovery, and the panel model. |
| Clean GCC Release build and CTest | A clean copy of the current source, without prior build files, compiled and passed all seven suites. Staged install and uninstall verified executables, session and application entries, resources, portal routing and configuration. Temporary source and staged archives passed SHA-256 verification. |
| Clang ASan and UBSan | The instrumented Debug build passed all seven CTest suites with no sanitizer findings on the final run. |
| Pointer protocol lifecycle | A real Wayland client with simulated input received exact relative timestamps and both delta pairs under a lock. Verified focus continuity, local confinement of relative and absolute moves, committed region changes, cursor hint and visibility, persistent and one-shot lifetimes, workspace transitions, interactive move and resize, button release on pointer disconnect and active surface destruction. Super+Shift+S suspended the lock and an injected drag captured the selected region into the clipboard. |
| Synthetic display state | Tested 1920×1080 at 60.000 and 179.982 Hz, invalid-rate rejection, backend commit rejection, confirmation and revert, restoration by serial identity after connector change, scale, transform, position, mocked adaptive sync and preferred-mode fallback. |
| Settings and wallpaper regressions | Tested rejected changes, repeated writes preserving the file inode, original TOML content preservation, invalid-config recovery, explicit adaptive acceleration, portrait and ultrawide preview pixels, cache invalidation and corrupt or missing sources. |
| Headless session with XWayland | Tested Settings IPC and UI error recovery, shell recovery, managed GTK windows and dialogs on Wayland and X11, screenshots and clipboard, repeated fractional-scale screencopy, timed display rollback and restored preferences on a two-output restart. |
| Nested Wayland with Kitty | Tested the managed shell, installed Nocturne opening and prior focus restoration, native window stacking, Settings and terminal picker, screenshot pixels and clipboard, repeated fractional-scale screencopy and a two-output restart with mixed-scale capture. |
| Standard image copy | A Wayland client created an output source, negotiated a shared-memory buffer, captured a frame and checked the expected output color. |
| XDG ScreenCast and PipeWire | A nested test used the staged wlroots backend with a private bus and PipeWire. It created a ScreenCast session, selected the synthetic monitor, opened the PipeWire remote, consumed three 1234×662 frames with different verified scene colors, and closed the session. The chooser was configured for the single synthetic output. |
| Audio service and panel model | A private PipeWire PulseAudio server and WirePlumber switched between two null sinks. The actual default sink and JSON volume and mute data reflected a muted 37% level and an unmuted 0% level. The panel model fixture checked the corresponding distinct states. |
| Build prerequisites and shell syntax | The build-only dependency probe resolved the installed cross-platform capability set on this host. Installer, archive and session scripts passed shell syntax checks. |

## Development failures and recoveries

- The sandbox blocked Unix socket binding or credentials and access to the parent Wayland socket. XWayland also rejected the sandbox's ownership mapping for its X11 socket directory. The isolated runtime tests used approved execution with host socket access.
- The initial constraint fixture exposed the empty wlroots region for a null client region. The regression passes with the surface input region fallback.
- ASan and UBSan identified an insertion-order bug in the new display identity code when saving a monitor rule for the first time. The rule table is now created before assigning its identity.
- Retaining fractional scale on the restart exposed a stale assertion in the old smoke test. Multi-output captures use the highest intersecting scale. The assertion now checks both encoded dimensions at that density.
- The host lacked a compatible D-Bus test daemon and the GStreamer PipeWire plugin. The downloaded daemon also needed a newer Expat. Staging those components under a temporary prefix enabled the portal test. No system libraries were replaced.
- The private audio server initially lacked the metadata provider for default devices. Starting private WirePlumber policy and D-Bus services enabled the sink-switching test.
- GCC's sanitizer linker scripts reference missing system runtimes. The separate Clang build used its bundled ASan and UBSan runtimes.

## Remaining verification

| Area | Pending evidence |
| --- | --- |
| Game and input hardware | The reported Roblox scenario, raw motion from real Wayland and XWayland games, physical libinput flat/adaptive changes, new mouse and touchpad setup, held modifiers across multiple keyboards, and interactive drag and resize. |
| Output hardware | DRM modesetting and EDID on physical outputs, 180 Hz persistence, adaptive sync, mixed-scale pointer confinement, GPU readback, cable hotplug, suspend/resume and standalone login. |
| Portal clients | OBS Studio, Discord and browsers. Interactive Slurp selection, multi-monitor portal streams, and the portal Screenshot method. |
| Shell and platform services | Audio device, volume, mute and profile changes, notification interoperability, tray icons, BlueZ, NetworkManager and logind authorization. |
| Visual and performance | Thumbnail selection and relisting on real high-DPI displays, high-refresh frame pacing, long-running memory use and DRM rendering load. |
| Deployment | Real display-manager launch on Silen Linux 2.0 Event Horizon, clean native installations on each supported distribution, and project-owner approval of distribution licensing. |

The verified changes are suitable for continued release-candidate testing. Standalone hardware validation and the release requirements above remain open.
