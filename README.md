# SilenWM v1.0

SilenWM is a tiling-first Wayland compositor and desktop shell for Silen Linux Event Horizon and other Linux distributions. It uses C++23, wlroots 0.20 and Qt 6. The 1.0.0 release candidate includes the Silen Panel, running-applications dock, Nocturne, Silen Settings and native screenshots. See the [release notes](RELEASE_NOTES.md) and [readiness report](docs/release-readiness.md).

## Install and launch

Run from the repository root as your regular user with `just` installed.

```sh
just install
```

The installer checks capabilities, presents a package transaction when dependencies are missing, provisions the pinned Nocturne launcher, builds, runs CTest and installs the desktop under `/usr`. Package installation and system file installation use standard `sudo` authorization. Select **SilenWM** in your display manager to launch the complete session.

Use a C++23 toolchain, CMake 3.25+, Ninja, wlroots 0.20.x built with XWayland support, Wayland client 1.22+, Qt 6 and Python 3.11+. The verified build and nested session use Fedora-based Silen Linux. Package-manager detection also covers APT, Pacman, Zypper, XBPS, APK and Portage and recognizes isolated Nix environments. See [Dependencies](docs/dependencies.md) and [Installation](docs/installation.md).

## Development

```sh
just check
just build
just test
just run
```

Run `just run` from a Wayland terminal to open a complete nested session. The default development configuration persists in `${XDG_STATE_HOME:-$HOME/.local/state}/silenwm/development/config.toml`. Set `SILENWM_CONFIG` to select another TOML file. The compositor prints its Wayland and IPC socket names. Stop the nested session from its panel, with **Super+Shift+E**, or by pressing **Ctrl+C** in the terminal that started it.

| Command | Purpose |
| --- | --- |
| `just deps` | Check and install missing capabilities, including Nocturne prerequisites when needed. |
| `just check` | Check build and desktop dependencies without a package transaction. |
| `just build` | Configure and incrementally build the full desktop with CMake and Ninja. |
| `just test` | Build and run the automated test suite. |
| `just run` | Start the development build as a nested Wayland session. |
| `just install` | Check dependencies, build, test and install the full session. |
| `just uninstall` | Remove the files recorded in the matching install manifest. |
| `just clean` | Clean generated Ninja targets in the selected build directory. |
| `just debug` | Build and run a Debug session with compositor diagnostics. |

Set `SILENWM_BUILD_DIR` to select a build directory, `SILENWM_PREFIX` to select an installation prefix or `SILENWM_BUILD_TYPE=Debug` to override the default Release build. CMake generates `compile_commands.json` in the build directory. Point clangd at it with `--compile-commands-dir=build-dev` or set the editor's compilation database path to `build-dev/compile_commands.json`.

```sh
cmake -S . -B build-dev -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-dev
ctest --test-dir build-dev --output-on-failure
```

Use `-DSILENWM_BUILD_SHELL=OFF` for a compositor build without Qt. Disabling both the shell and compositor builds the CLI and the tiling test.

## Use the desktop

- **Super+Space** opens [Nocturne](docs/nocturne.md) for application and Flatpak search. **Super+Tab** opens the native running-window switcher.
- **Super+I** opens Silen Settings. In **About**, copy a diagnostic report for reviewed bug reports. In **Wallpaper**, put images in `~/Pictures/Wallpapers/` and click a thumbnail to apply it immediately. Set the fitting mode or choose a specific output. A missing or unreadable image shows the configured solid background.
- **Super+Enter** launches the configured terminal. **Super+Q** closes a window, **Super+V** toggles floating and **Super+F** toggles fullscreen.
- **Super+H/J/K/L** focuses by direction. Add **Shift** to swap tiled windows. Add **Ctrl** to adjust the active master split or resize a floating window. **Super+left drag** moves floating windows and **Super+right drag** resizes them.
- Use **Super+1–9** to change workspaces, and add **Shift** to move a window to another workspace. The panel workspace indicators follow compositor state.
- **Super+Shift+S** selects a screenshot region. Drag to capture and copy it as a PNG, or press Escape to cancel. Settings also supports monitor, window-area and all-output captures.
- Click a running application in the dock to focus it or choose from its windows. Middle-click closes its focused or first window, and right-click opens window actions. The dock disappears when the last window closes.

Configuration lives in `$XDG_CONFIG_HOME/silenwm/config.toml` or `~/.config/silenwm/config.toml`. Live settings persist through the compositor's IPC and TOML transaction.

## Screen sharing

The standalone session routes monitor capture to `xdg-desktop-portal-wlr` with PipeWire and WirePlumber. Use **Screen Capture (PipeWire)** in OBS or the browser's screen-share dialog. The installer checks the GTK general portal, wlroots capture portal and Slurp monitor selector. Window sharing and physical OBS recording are tracked in the [readiness report](docs/release-readiness.md). See the [portal setup documentation](https://github.com/emersion/xdg-desktop-portal-wlr#running).

## Uninstall

```sh
just uninstall
```

Use the same prefix as installation. Uninstall preserves your TOML, wallpapers, independently installed Nocturne and system dependencies.

## Verify a live session

From a terminal on a Wayland desktop with Kitty installed, run the isolated smoke test.

```sh
just build
python3 tests/session-smoke.py build-dev --backend wayland --shell --idle \
  --client 'kitty -o linux_display_server=wayland -o allow_remote_control=no'
```

The smoke test checks managed session startup and crash recovery, shell geometry, window focus, wallpaper and style changes, output identification, display rollback, screenshot pixels and clipboard transfer. It uses installed Nocturne when found, or a GTK3 fixture with the upstream identity when PyGObject is available. For interactive and hardware verification, see [Settings](docs/settings.md) and [Handoff](HANDOFF.md).

See [IPC](IPC.md), [Installation](docs/installation.md), [Dependencies](docs/dependencies.md), [Troubleshooting](docs/troubleshooting.md), the [hardware checklist](docs/hardware-checklist.md) and the [roadmap](ROADMAP.md).

## Contribute and licensing

See [CONTRIBUTING.md](CONTRIBUTING.md) and [SECURITY.md](SECURITY.md). This checkout does not declare a SilenWM distribution license. The project owner must provide one before publishing release artifacts. Nocturne is an independent upstream project with its own license.
