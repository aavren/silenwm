# Silen Settings

Open **Silen Settings** from the launcher or with **Super+I**. Silen Settings is a native Qt 6 application. It observes compositor state over the existing same-user IPC socket and applies supported TOML settings to the active session.

| Page | Active controls |
| --- | --- |
| Appearance | Wallpaper and per-output overrides, fitting, borders, gaps, shell accent, interface font and size, window and shell animations, restore defaults. |
| Displays | Current resolution and refresh rate, advertised modes, scale, position and orientation. Test changes to start a 15-second confirmation period. Timeout, explicit revert and failed persistence restore the previous output configuration when accepted by the backend. |
| Window management | Horizontal or vertical master stack, grid, monocle, default floating for new windows, master ratio, borders, gaps, focus follows pointer and floating placement. |
| Workspaces | Count per output, a default workspace, names in workspace tooltips and empty workspace visibility. Reducing the count moves affected windows to the last remaining workspace. |
| Keyboard shortcuts | Standard shortcut recording, conflict checks, custom launch commands, remove custom commands, restore defaults, window and workspace movement and keyboard resizing. |
| Panel and dock | Visibility, panel height, date and clock format, workspace style, status modules, dock position and icon size, auto-hide and pin management. |
| Mouse and touchpad | Device-sensitive speed, available acceleration profiles, natural scrolling, tapping, touchpad enablement and left-handed mode using libinput. |
| Network | NetworkManager status, interfaces, Wi-Fi networks, radio control, disconnect and saved or open network activation. Personal WPA passwords use a masked field and a volatile NetworkManager D-Bus request. |
| Audio | Default output and input, device selection, levels and mute through a PulseAudio-compatible server. |
| Startup applications | Add a desktop entry or executable, disable it without removing it, and remove entries. Active at the next login. |
| About | Running version, revision, backend, renderer, wlroots, Qt, distribution, kernel, CPU, GPU driver or PCI identity where available, memory and outputs. |

Window corner radii, dynamic workspaces, custom workspace-to-output assignment, window rules, output power toggling and primary designation are unavailable through the current backend. Screenshots use an external tool that can be bound to a custom shortcut. Screen lock requires a separately configured lock program. New enterprise and hidden network provisioning uses an external NetworkManager client. System changes from the Network and Audio pages are read-only in a nested session.

## Wallpapers

On the Appearance page, use **Open Wallpapers Folder** to open `~/Pictures/Wallpapers/`. Silen Settings creates it on first use as the session user. The grid discovers PNG, JPEG, JPG and WebP files and other raster formats supported by the installed Qt image handlers. Select a thumbnail to apply it immediately. **All displays** sets the shared image and clears per-output overrides. Selecting an output changes only that output.

Preview images are generated on worker threads and cached in the XDG cache location for Silen Settings. The source path, file identity, size and change timestamp determine whether a thumbnail is current. The wallpaper renderer loads only selected images and reuses a decoded image across outputs. It uses full-output layer-shell surfaces below application windows and shell controls. A deleted or unreadable selected image leaves the solid fallback visible, and the selection remains available when the file returns.

## Hardware checks

In a standalone session, verify physical monitor changes and confirmation, libinput userspace controls, NetworkManager authorization, audio devices and system tray integration. For interactive nested checks, exercise keyboard shortcut recording, launcher focus restoration, dock auto-hide and a wallpaper change while resizing the parent window. Inspect the active configuration via `silenctl settings`.
