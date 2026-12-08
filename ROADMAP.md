# SilenWM roadmap

## v1.0 stabilization

- Validate Settings edits and persistence, default audio changes, dialogs, OBS recording and browser sharing on a standalone DRM session.
- Compare affected application paths on NVIDIA and other available GPUs at native refresh rates.
- Validate a clean dependency transaction and display-manager login before expanding distribution claims.
- Confirm the project license and publish only after the owner approves the [release gates](docs/release-readiness.md).

| Area | Status | Milestone |
| --- | --- | --- |
| Foundation | Implemented | C++23 compositor, wlroots 0.20, same-user IPC and native Qt layer-shell transport. |
| Launcher and dock | Implemented | External Nocturne integration, separate window switcher, running-applications dock. A full upstream Nocturne build and app activation test remain pending. |
| Screenshots | Implemented | Compositor region overlay, output and window-area capture, clipboard image ownership, configurable file saving. Interactive drag and DRM tests remain pending. |
| Settings | Implemented | Searchable categories, portable preferences, presets, validated style changes, wallpaper, graphical monitor arrangement, window rules and workspace preferences. |
| Display safety | Implemented | Output mode, scale, position, orientation and adaptive-sync trials with rollback. Output power and primary designation remain pending. |
| Window management | In progress | Expand real-client coverage of input, hotplug, fractional scale, window rules and XWayland. |
| Desktop services | In progress | Notifications, BlueZ, NetworkManager and PulseAudio-compatible integrations. Verify authorized hardware actions and private-bus availability. |
| Desktop services | Planned | Real lock backend, idle policy, notification app preferences, workspace overview and portal screen sharing. |
| Distribution | In progress | Validate real package transactions and login sessions across distribution families. Keep incompatible wlroots ABIs isolated. |
