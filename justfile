build_dir := env_var_or_default("SILENWM_BUILD_DIR", "build-dev")
prefix := env_var_or_default("SILENWM_PREFIX", "/usr")

build:
    cmake -S . -B "{{build_dir}}" -G Ninja -DCMAKE_INSTALL_PREFIX="{{prefix}}" -DCMAKE_BUILD_TYPE=Debug -DSILENWM_BUILD_COMPOSITOR=ON -DSILENWM_BUILD_SHELL=ON -DBUILD_TESTING=ON
    cmake --build "{{build_dir}}"

check:
    ./scripts/dependencies/deps.sh check

deps:
    ./scripts/dependencies/deps.sh install

test: build
    ctest --test-dir "{{build_dir}}" --output-on-failure

run: build
    ./scripts/dev-session.sh "{{build_dir}}"

install:
    #!/bin/sh
    set -eu
    if [ -n "${DESTDIR:-}" ]; then ./scripts/dependencies/deps.sh check-build; else just deps; fi
    just test
    ./scripts/install-session.sh install "{{build_dir}}" "{{prefix}}"

uninstall:
    ./scripts/install-session.sh uninstall "{{build_dir}}" "{{prefix}}"

clean:
    cmake --build "{{build_dir}}" --target clean

debug: build
    WAYLAND_DEBUG=client ./scripts/dev-session.sh "{{build_dir}}"
