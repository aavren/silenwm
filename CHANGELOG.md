# Changelog

## 1.0.0 · release candidate

- Add Wayland relative pointer, locking and confinement. Preserve the focused pointer during capture and button drags, respect hidden client cursors, and clear held input on device removal.
- Default new libinput configurations to flat acceleration and report the active profile and speed per device. Preserve existing explicit acceleration preferences.
- Restore exact confirmed display modes in milliHertz, including display identity, scaling, position, transform and supported adaptive sync. Safely fall back when a saved mode is unavailable.
- Apply accepted settings through targeted runtime handlers. Avoid writing unchanged TOML and keep a session usable with defaults while a malformed configuration is being repaired.
- Render centered, full-image wallpaper previews in fixed-size cells and cache high-DPI thumbnails. Reflect the saved screenshot directory in Settings.
- Add protocol-level capture, synthetic display persistence, input lifecycle, wallpaper and configuration regressions. Record the release evidence in the bug audit, Settings audit and test report.
- Synchronize panel, dock and wallpaper with the accepted compositor settings snapshot. Keep configuration valid after live edits and restore rejected graphical controls.
- Resolve the default sink before reading a single audio level and mute snapshot. Distinguish zero volume from mute and service failure.
- Keep tiled, floating, transient, fullscreen and overlay windows in their proper scene layers.
- Add desktop-specific XDG portal routing, standard output image capture, and activation environment setup before launching the shell.
- Advertise presentation feedback and viewporter support, enable DMA-BUF feedback and explicit sync when supported, and skip redundant geometry updates.
- Redesign the About page and add clipboard diagnostics.
- Centralize v1.0.0 in CMake. Add Release builds, a GCC and Clang CI workflow, staged tests, local archives and a hardware verification checklist.
