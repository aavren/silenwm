# SilenWM

SilenWM is a tiling-first Wayland compositor and desktop shell for Silen Linux Event Horizon and other Linux distributions. It uses C++23, wlroots 0.20 and Qt 6. The session includes the Silen Panel, vertical application dock, Silen Launcher and Silen Settings.

## Install and launch

Run from the repository root as your regular user with `just` installed.

```sh
just install
```

The installer checks capabilities, presents a package transaction when dependencies are missing, builds, runs CTest and installs the desktop under `/usr`. Package installation and system file installation use standard `sudo` authorization. Select **SilenWM** in your display manager to launch the complete session.

The Fedora package mapping is the primary target. Arch has published packages for the critical wlroots and protocol requirements. Other distribution mappings are provisional. See [Dependencies](docs/dependencies.md) and [Installation](docs/installation.md).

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
| `just deps` | Check and install missing capabilities using supported package mappings. |
| `just check` | Check build and desktop dependencies without a package transaction. |
| `just build` | Configure and incrementally build the full desktop with CMake and Ninja. |
| `just test` | Build and run the automated test suite. |
| `just run` | Start the development build as a nested Wayland session. |
| `just install` | Check dependencies, build, test and install the full session. |
| `just uninstall` | Remove the files recorded in the matching install manifest. |
| `just clean` | Clean generated Ninja targets in the selected build directory. |
| `just debug` | Run the nested session with Wayland client protocol logging. |

Set `SILENWM_BUILD_DIR` to select a build directory and `SILENWM_PREFIX` to select an installation prefix. CMake generates `compile_commands.json` in the build directory. Point clangd at it with `--compile-commands-dir=build-dev` or set the editor's compilation database path to `build-dev/compile_commands.json`.

```sh
cmake -S . -B build-dev -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-dev
ctest --test-dir build-dev --output-on-failure
```

Use `-DSILENWM_BUILD_SHELL=OFF` for a compositor build without Qt. Disabling both the shell and compositor builds the CLI and the tiling test.

## Use the desktop

- **Super+Space** or the Silen pulsar button opens the launcher. It searches running windows, installed applications and Flatpak exports. Use arrows, Enter, Escape, **Ctrl+1–9** and **Ctrl+R** for app catalog refresh.
- **Super+I** opens Silen Settings. In **Appearance**, put images in `~/Pictures/Wallpapers/` and click a thumbnail to apply it immediately. Set the fitting mode or choose a specific output. A missing or unreadable image shows the configured solid background.
- **Super+Enter** launches the configured terminal. **Super+Q** closes a window, **Super+V** toggles floating and **Super+F** toggles fullscreen.
- **Super+H/J/K/L** focuses by direction. Add **Shift** to swap tiled windows. Add **Ctrl** to adjust the active master split or resize a floating window. **Super+left drag** moves floating windows and **Super+right drag** resizes them.
- Use **Super+1–9** to change workspaces, and add **Shift** to move a window to another workspace. The panel workspace indicators follow compositor state.
- Click a dock application to launch or cycle its windows, middle-click to close a window, and right-click for pinning and per-window actions. The launcher-only dock stays compact and releases the work-area reservation when the final application leaves.

Configuration lives in `$XDG_CONFIG_HOME/silenwm/config.toml` or `~/.config/silenwm/config.toml`. Live settings persist through the compositor's IPC and TOML transaction. The dock uses its existing per-session pin profile in `$XDG_STATE_HOME/silenwm` or `~/.local/state/silenwm`.

## Verify a live session

From a terminal on a Wayland desktop with Kitty installed, run the isolated smoke test.

```sh
just build
python3 tests/session-smoke.py build-dev --backend wayland --shell --idle \
  --client 'kitty -o linux_display_server=wayland -o allow_remote_control=no'
```

The smoke test checks managed session startup and crash recovery, IPC settings, shell reservations, native Settings mapping, tiling, fullscreen, focus, display trials and wallpaper persistence across a session restart. For interactive and hardware verification, see [Settings](docs/settings.md) and [Handoff](HANDOFF.md).

See the [IPC reference](IPC.md), [Installation](docs/installation.md), [Dependencies](docs/dependencies.md) and [Roadmap](ROADMAP.md).
