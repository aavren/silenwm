# SilenWM v1.0

SilenWM is an independent C++23 Wayland compositor and desktop shell using wlroots 0.20 and Qt 6. This candidate includes automatic tiling, floating windows and transient dialogs, a compact live panel, and a dock that shows running applications.

Silen Settings applies supported appearance, wallpaper, layout and shell changes live. The desktop uses Nocturne as its external application launcher. **Super+Shift+S** copies a selected screen region as PNG. Monitor capture is exposed through Wayland protocols and routed to the wlroots XDG portal for compatible recording and sharing applications.

Install from a compatible distribution with `just install`. The workflow checks both build and runtime capabilities, provisions Nocturne separately and installs the display manager entry. See the [installation guide](docs/installation.md) and [dependency matrix](docs/dependencies.md).

Public deployment is pending the [release gates](docs/release-readiness.md). The [hardware checklist](docs/hardware-checklist.md) covers standalone display manager startup, monitor recording in OBS and browsers, GPU performance, audio switching and physical displays. The repository owner must declare the SilenWM distribution license before publishing archives or packages.
