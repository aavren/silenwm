# SilenWM development handoff

## Repository migration

The repository root is the C++23 CMake project. It builds the wlroots compositor from `src/main.cpp`, `src/core/compositor.cpp`, `src/core/ipc.cpp`, and the shared configuration, logging, and tiling code. It also builds `silenctl` and the layout test. The active build uses no Rust source, Cargo files, or Rust tooling. The panel and settings prototypes remain in `src/` and `include/` for future integration.

The C++ project files were moved from `cpp/` and verified byte for byte. `config/silenwm.toml` is the C++ sample, and `config/silenwm.desktop` is the session entry. Both older configuration files and the original source are in the Rust archive. The obsolete CMake and Ninja build trees were removed.

### Local Rust archive

The archive branch is `archive/rust-prototype` at commit `6fba6a793e92b6c049dc10c7299bb34f901df430`. The usual checkout's Git metadata was mounted read-only, so the verified branch lives in the ignored local bare repository `.silenwm-archive/rust.git`. The earlier development status is preserved verbatim in `.silenwm-archive/DEVELOPMENT_STATUS.md`. The archive contains its own Git objects. No remote was modified.

Inspect the archive from the repository root:

```sh
git --git-dir=.silenwm-archive/rust.git log --oneline archive/rust-prototype
git --git-dir=.silenwm-archive/rust.git fsck --full
```

To import the archive branch into the main checkout when its Git metadata is writable:

```sh
git fetch ./.silenwm-archive/rust.git \
    refs/heads/archive/rust-prototype:refs/heads/archive/rust-prototype
```

## Verified on the migrated tree

- A fresh GCC and Ninja build of the full C++ project succeeded on Silen Linux 1.5 with wlroots 0.20.2. The compiler reported two unused helper warnings in the existing compositor source.
- CTest passed the tiling test, covering horizontal and vertical splits, grid, gaps, fitted borders, tiny outputs, and directional neighbor scoring.
- Staged installation produced `silenwm`, `silenctl`, the sample TOML, and the Wayland session entry. The manifest-based uninstall removed all four staged files. The session entry retains the `DesktopNames` key, also present in the installed COSMIC session entry. The generic `desktop-file-validate` utility rejects that key in application entries.
- SilenWM was reported to have started under a nested Wayland session on the host before the migration. In this execution environment the post-migration nested smoke test reached wlroots and received `EPERM` while connecting to the parent Wayland display. The headless attempt created its Pixman renderer and received `EPERM` when binding the Wayland socket. Live IPC, rendering, input, and clean exit require a session that permits local Unix sockets.

## Build and test

```sh
cmake -S . -B build-dev -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-dev
ctest --test-dir build-dev --output-on-failure

python3 tests/session-smoke.py build-dev
python3 tests/session-smoke.py build-dev --backend wayland \
    --client foot --client weston-simple-shm

stage_dir=$(mktemp -d)
cmake --install build-dev --prefix "$stage_dir"
cmake --build build-dev --target uninstall
```

The verified fresh build used a temporary directory, `/tmp/silenwm-root-build.knwQab`, in place of `build-dev`. For a CLI-only build, configure with `-DSILENWM_BUILD_COMPOSITOR=OFF`. The [README](README.md) includes nested launch, logging, and shutdown instructions. The [IPC reference](IPC.md) describes the live protocol.

## Implementation and remaining work

- The compositor implements nested and headless wlroots backends, XDG toplevels and popups, layer-shell surfaces, XWayland integration, workspace management, and TOML-configured bindings. Output-mode and workspace-count settings currently apply at output setup.
- Both tiling orientations, directional focus and tile swaps, floating and fullscreen transitions, and dialog placement are implemented. The smoke runner exercises real XDG windows and verifies retiling and teardown when sockets are available. Keyboard, pointer, rendering, and dialog behavior also need interactive verification.
- The active IPC server accepts same-user peers and exchanges newline-delimited JSON. Previous offline fixtures passed request validation, dispatch, and configuration reload, including preserving explicit bindings and keeping the active settings on parse failure.
- Output management still lacks client apply/test handlers. XWayland, layer-shell exclusive zones, multi-output operation, and DRM need integration tests. The Qt panel and settings sources remain unfinished, and the launcher is planned.

Run both smoke modes in a socket-enabled session after a clean root build. Once the nested session passes with real clients, the next desktop milestone is a layer-shell panel backed by IPC workspace and window state.

## Files changed in the migration

- Moved `CMakeLists.txt`, `IPC.md`, `cmake/`, the C++ `config/`, `include/`, `src/`, and `tests/` into the repository root.
- Retired the old Rust `src/`, Cargo files, legacy configuration, and obsolete generated build trees. Preserved the earlier development status in the local archive.
- Updated `.gitignore`, `README.md`, `HANDOFF.md`, and `ROADMAP.md`.
