# Build and desktop dependencies

`just check` detects the distribution from `/etc/os-release` and probes executables, C and C++23 compiler support, pkg-config providers, protocol XML and Qt runtime plugins. Configure CMake 3.25 or newer and use Ninja. Tests and session autostart use Python 3.11 or newer.

The compositor directly builds against wlroots **0.20.x** with XWayland enabled, the Wayland server and scanner, libinput, xkbcommon, Pixman, libdrm, zlib, JsonCpp and toml++. The Qt shell uses Wayland client 1.22 or newer and standard and wlr protocol XML. wlroots development metadata supplies the applicable DRM, XCB and graphics headers. SilenWM keeps its C++ compatibility copies of selected wlroots headers in the build tree. The shell uses Qt 6 Gui, Network, DBus, Widgets and Concurrent. Install Qt's Wayland platform plugin and the WebP image-format plugin for the full desktop. Desktop-entry activation uses `gio`. A missing Nocturne installation adds Git, Cargo, Rust, GTK 3.24 development files, and `flock` to the required capabilities. Flatpak, BlueZ, and libcanberra are optional.

NetworkManager and `nmcli`, PipeWire with `pipewire-pulse` or PulseAudio and `pactl`, UPower, and systemd-logind are used when present. A standalone session can import its environment into the session bus and systemd user activation environment using `dbus-update-activation-environment`. A nested session uses a private D-Bus instance if `dbus-run-session` is installed. Otherwise, session D-Bus activation is unavailable in the nested session.

## Package managers

| Family | Adapter | Validation |
| --- | --- | --- |
| Fedora and compatible Fedora-based distributions | DNF or DNF5 | Build and nested integration verified with installed wlroots 0.20.2 on Fedora-based Silen Linux. DNF resolved Rust, Cargo and GTK3 development package candidates using Silen’s release version. A privileged package transaction and clean-system run remain pending. |
| Arch and compatible distributions | pacman | Verified the published `wlroots0.20` and `wlr-protocols` package mappings. A clean install is pending. |
| Debian and Ubuntu | APT | Provisional. Requires a repository with an actual `libwlroots-0.20-dev` package and separately available wlr protocol XML. |
| openSUSE | Zypper | Provisional. Use preinstalled compatible wlroots 0.20 and protocol files or an isolated build prefix. |
| Void Linux | XBPS | Provisional. Use preinstalled compatible wlroots 0.20 and protocol files or an isolated build prefix. |
| Alpine Linux | APK | Package mapping and selection fixtures. Automatic wlroots provisioning is unavailable without a validated 0.20 provider. |
| Gentoo | Portage | Package mapping and selection fixtures. The existing wlroots slot must supply the required ABI. |
| NixOS | Nix isolated environment | Recognized. Use a pinned Nixpkgs environment that exports the required capabilities. The installer does not run imperative package transactions. |

The capability-to-package mappings are in [packages.tsv](../scripts/dependencies/packages.tsv). The installer resolves required capabilities against enabled repositories before a transaction and can try ordered package alternatives. Missing protocol mappings and unavailable safe wlroots 0.20 providers stop dependency installation before a package transaction. Package managers retain their normal confirmation prompts. Failed downloads, repository problems and failed transactions return errors.

- [Fedora wlroots package](https://packages.fedoraproject.org/pkgs/wlroots/wlroots/fedora-rawhide.html) and [Fedora Qt image formats](https://packages.fedoraproject.org/pkgs/qt6-qtimageformats/).
- [Arch wlroots 0.20 development files](https://archlinux.org/packages/extra/x86_64/wlroots0.20/files/) and [Arch wlr-protocols package](https://archlinux.org/packages/extra/any/wlr-protocols/).

## Isolated dependency build

When the host packages supply a different wlroots ABI, use a verified upstream 0.20.x release from [wlroots](https://gitlab.freedesktop.org/wlroots/wlroots/-/tags). Build it with Meson and install it as your user under a dedicated prefix such as `$HOME/.local/silenwm-deps`, with XWayland enabled and compatible development libraries. Put the matching wlr protocol XML and its pkg-config metadata in the same prefix if the host lacks them. Verify the capability before building SilenWM.

```sh
dep_prefix="$HOME/.local/silenwm-deps"
export PKG_CONFIG_PATH="$dep_prefix/lib/pkgconfig:$dep_prefix/lib64/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
export CMAKE_PREFIX_PATH="$dep_prefix${CMAKE_PREFIX_PATH:+:$CMAKE_PREFIX_PATH}"
export LD_LIBRARY_PATH="$dep_prefix/lib:$dep_prefix/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
pkg-config --modversion wlroots-0.20
just check
just build
just test
just run
```

For a display-manager session, its environment must also resolve the isolated runtime libraries. A system installation on an unsupported ABI is pending distribution-specific packaging. Keep the system compositor's libraries and graphics stack in place.

On NixOS, provision the listed capabilities in a development shell with a pinned Nixpkgs input carrying wlroots 0.20. Run `just check` inside that environment before building. Use a writable prefix for development or package the build declaratively for display-manager use. On immutable distributions, use a compatible toolbox, container or local build prefix and stage artifacts for the operating system's native deployment workflow.

## Screen sharing runtime dependencies

A full desktop install checks the main XDG Desktop Portal D-Bus service, metadata for the GTK and wlroots backends, PipeWire, WirePlumber, Slurp, the D-Bus activation environment updater, and the PulseAudio-compatible `pactl` client. The build-only checks used for staged packaging leave these runtime packages to the target distribution.

Fedora 45 metadata resolved `xdg-desktop-portal-wlr`, `xdg-desktop-portal-gtk` and `slurp`. Fedora packages were extracted under a temporary prefix for isolated tests. Refer to the [readiness report](release-readiness.md) for what was verified. The Debian, Arch, openSUSE, Void, Alpine, Gentoo and Nix paths continue to require release-specific validation.
