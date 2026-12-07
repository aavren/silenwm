# Installation and session startup

```sh
cd ~/silenwm
just check
just install
```

`just install` performs capability checks, displays any needed package transaction, provisions Nocturne, builds with Ninja, runs CTest and installs the session. Build and staging files are created with the invoking user's permissions. System file copies use standard authorization when the prefix is protected. The default prefix is `/usr`.

The installation includes `silenwm`, `silenctl`, `silen-panel` with its dock and wallpaper components, `silen-launcher` for window switching, `silen-settings`, the shared theme and icon, sample TOML, `silen-autostart`, a Settings desktop entry, and the Wayland session entry. Shell protocol bindings are embedded in their executables. Select **SilenWM** in the display manager. Existing session selection and display-manager configuration are left to the user.

`silen-session` hands process ownership to the compositor. The compositor owns native screenshot selection and clipboard images. It allocates its local Wayland and IPC sockets and starts the backend before launching the managed shell. It starts one panel process, which owns both the panel and dock. A crashed panel is restarted after a short delay. Session-owned clients receive the compositor's Wayland, optional XWayland and IPC addresses. The XDG startup helper honors user masks, desktop visibility and `TryExec`, and suppresses configured desktop-entry duplicates.

Development and installed sessions use the same entry point. The nested entry point connects to the parent Wayland display only for the compositor backend and gives child applications the child display's socket. Host power actions are disabled in nested sessions, network and audio changes are read-only there, and host XDG autostart entries are skipped. Nested sessions do not import variables into the host D-Bus or systemd environment.

## Stage and uninstall

```sh
stage_dir=$(mktemp -d)
DESTDIR="$stage_dir" just install
DESTDIR="$stage_dir" just uninstall
```

For a nonstandard prefix, set `SILENWM_PREFIX` for installation and uninstall. Display managers discover entries from their configured XDG data directories. A custom prefix outside those directories can be started directly via its `bin/silen-session`. A standalone session needs a suitable seat and DRM environment supplied by the display manager.

```sh
just uninstall
```

Uninstall reads the system manifest for the selected prefix, or the build manifest with `DESTDIR`. It removes listed files and preserves the user's configuration, dock pins, launcher history, and wallpapers. Use the same build directory, prefix and staging root for staging and uninstall.

## Preview and advanced installation

```sh
SILENWM_DRY_RUN=1 just install
SILENWM_SKIP_DEPS=1 just install
```

The dry run probes installed capabilities and displays the dependency and Nocturne plan. It performs no package transaction, build or provisioning. The skip option checks your existing dependencies before continuing and still provisions Nocturne when required.

Staging covers the native SilenWM artifacts. Nocturne is an independently managed dependency of the destination session. It is installed to the invoking user's executable directory during a regular installation. The installed session includes that directory in executable discovery. [Nocturne integration](nocturne.md)
