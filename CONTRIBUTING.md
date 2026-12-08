# Contributing to SilenWM

Build from a compatible Linux environment with a C++23 compiler, Ninja, Qt 6 and wlroots 0.20.x. Use the root CMake project. See the [dependency guide](docs/dependencies.md).

```sh
SILENWM_BUILD_DIR=build-debug SILENWM_BUILD_TYPE=Debug just test
python3 tests/session-smoke.py build-debug --backend wayland --shell \
  --client 'kitty -o linux_display_server=wayland -o allow_remote_control=no'
```

Include the expected behavior, a reproducible procedure and test results in a change. For desktop issues, include a reviewed About report and specify whether the session was nested or standalone. Run the relevant steps in the [hardware checklist](docs/hardware-checklist.md) for graphics, input, audio and portal changes.

Keep Nocturne changes upstream in its independent repository and remove private information from reports, configuration examples and logs.
