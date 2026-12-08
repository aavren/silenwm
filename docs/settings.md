# Silen Settings

Open **Silen Settings** from the launcher or with **Super+I**. Silen Settings is a native Qt 6 application. It observes compositor state over the existing same-user IPC socket and applies supported TOML settings to the active session.

| Page | Active controls |
| --- | --- |
| Overview | Import, export or reset portable preferences with commands and hardware selections excluded. |
| Style | Independent shell colors, live typography and cursor settings, presets, custom theme preview, import and export. |
| Wallpaper | Instant wallpaper selection, fitting and per-output overrides. |
| Application launcher | Nocturne status, launch shortcut, and its supported theme, icons, results, description and terminal preferences. |
| Screenshots | Region, monitor, window-area and all-output capture, clipboard, optional file saving and feedback. |
| Displays | Graphical arrangement, output identification, current resolution and refresh rate, advertised modes, scale, position, orientation and adaptive sync when supported. Test changes to start a 15-second confirmation period. Timeout, explicit revert and failed persistence restore the previous output configuration when accepted by the backend. |
| Window management | Horizontal or vertical master stack, grid, monocle, default floating for new windows, master ratio, borders, gaps, focus follows pointer, focus wrapping, floating dimensions and snapping, plus application rules. |
| Workspaces | Count per output, a default workspace, names in workspace tooltips and empty workspace visibility. Reducing the count moves affected windows to the last remaining workspace. |
| Keyboard shortcuts | Standard shortcut recording, conflict checks, custom launch commands, remove custom commands, restore defaults, window and workspace movement and keyboard resizing. |
| Panel and dock | Visibility, panel height, date and clock format, workspace style, status modules, dock position and icon size, auto-hide, opacity, spacing, output scope and reservations. |
| Mouse and touchpad | Device-sensitive speed, available acceleration profiles, natural scrolling, tapping and drag, scroll methods, middle-button emulation, disable while typing, touchpad enablement and left-handed mode using libinput. Touchpad enablement recovers after the other pointer disconnects. |
| Network | NetworkManager status, interfaces, Wi-Fi networks, radio control, disconnect and saved or open network activation. Personal WPA passwords use a masked field and a volatile NetworkManager D-Bus request. |
| Audio | Default output and input, device selection, levels, mute, card profiles and playback-stream volume through a PulseAudio-compatible server. |
| Startup applications | Add a desktop entry or executable, disable it without removing it, and remove entries and set launch delays. Active at the next login. |
| About | Running version, revision, backend, renderer, wlroots, Qt, distribution, kernel, CPU, GPU driver or PCI identity where available, memory, Nocturne status and outputs. |

| Bluetooth | BlueZ adapter and device listing, power, discovery, pairing, connection and removal. Interactive pairing uses the system agent. |
| Notifications | Silen banner preferences and bounded session history when the session bus service is available. |
| Session | Confirmed logout from the current SilenWM session. |

Remaining backend work includes window corner radii and title bars, dynamic workspaces, custom workspace-to-output assignment, output power toggling and primary designation, and automatic session locking. Screen lock requires a separately configured lock program. New enterprise and hidden network provisioning uses an external NetworkManager client. System changes from the Network and Audio pages are read-only in a nested session.

## Wallpapers

On the Wallpaper page, use **Open Wallpapers Folder** to open `~/Pictures/Wallpapers/`. Silen Settings creates it on first use as the session user. The grid discovers PNG, JPEG, JPG and WebP files and other raster formats supported by the installed Qt image handlers. Select a thumbnail to apply it immediately. **All displays** sets the shared image and clears per-output overrides. Selecting an output changes only that output.

Preview images are generated on worker threads and cached in the XDG cache location for Silen Settings. The source path, file identity, size and change timestamp determine whether a thumbnail is current. The wallpaper renderer loads only selected images and reuses a decoded image across outputs. It uses full-output layer-shell surfaces below application windows and shell controls. A deleted or unreadable selected image leaves the solid fallback visible, and the selection remains available when the file returns.

## Hardware checks

In a standalone session, verify physical monitor changes and confirmation, libinput userspace controls, NetworkManager authorization, audio devices and system tray integration. For interactive nested checks, exercise keyboard shortcut recording, launcher focus restoration, dock auto-hide and a wallpaper change while resizing the parent window. Inspect the active configuration via `silenctl settings`.

## Screenshots and rules

Press **Super+Shift+S** and drag over the desired area. The compositor removes its overlay before reading scene pixels. It offers clipboard data as `image/png` until the selection changes. Saving and feedback are off by default. A focused-window capture reads its visible screen rectangle and includes any overlapping content. For manual checks, drag across multiple monitors and try Escape before and during a drag.

Window rules match exact Wayland app IDs or XWayland classes, or a title substring. The first matching rule applies when the window opens. Floating sizes and coordinates are clamped to the target output. Nocturne is managed separately by the compositor.

## v1.0 settings behavior audit

| Page | When accepted changes take effect and what still needs verification |
| --- | --- |
| Overview | Import and reset update supported settings through IPC. Export writes portable settings. Command-bearing and hardware-specific values are excluded. |
| Style | Colors, font sizes, borders, gaps, cursor and shell motion use the active session. Applications that load their cursor or icon theme at startup may require reopening. The built-in, imported and custom theme paths use the same validated settings. Window corner radius and title bars remain unavailable. |
| Wallpaper | Selection, per-monitor override, fitting and solid fallback apply live. The folder and thumbnail cache belong to the current user. |
| Displays | Arrangement, scale, transform, supported modes, refresh and adaptive sync use a timed trial. Confirmed settings persist. Output power controls and primary designation are unavailable in Settings. Physical modes and VRR still need hardware verification. |
| Window management | Layout, ratio, gaps, borders and focus policies apply live. Floating dimensions, centering and application rules affect new windows. Snapping affects future moves. |
| Workspaces | Count, names, switching wrap and empty indicators update live. Default workspace applies when outputs initialize. Dynamic workspaces and output assignment are unavailable. |
| Panel and dock | Edge, visibility, height, opacity, clock, date, workspaces, modules, icon size, spacing, position, indicators, auto-hide, output scope and work-area reservation apply live. Network, audio, battery and tray items still depend on their services or devices. |
| Keyboard shortcuts | Standard and custom bindings rebuild on acceptance. Conflicts leave the prior binding in effect. Recording requires focus on the Settings window. |
| Mouse and touchpad | libinput speed, profile, scroll methods, tapping, drag, middle emulation, hand preference and touchpad options are available only when detected. Hardware settings need standalone testing. The compositor keeps or restores touchpad operation if it is the only usable pointer. |
| Screenshots | Clipboard, disk saving, filename, destination, notification and available camera sound apply to the next capture. At least one image destination is required. |
| Application launcher | Nocturne reads its own supported configuration on its next invocation. Launcher shortcut changes use compositor IPC. |
| Audio, Network and Bluetooth | Changes go to the actual desktop services immediately when present and authorized. Nested Audio and Network pages restrict host mutations. |
| Notifications | Banner visibility, history, do-not-disturb, default timeout and position use the running Silen notification service. Another daemon can own the session bus name. |
| Startup applications | Application entries, delays and enablement are persisted for the next login. |
| Session | The logout action confirms before ending the current session. Idle locking and idle power controls are unavailable on this page. |
| About | Displays build and runtime details and copies a report. Hardware and portal status use independent asynchronous queries. |
