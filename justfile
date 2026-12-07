build_dir := env_var_or_default("SILENWM_BUILD_DIR", "build-dev")
prefix := env_var_or_default("SILENWM_PREFIX", "/usr")
build_type := env_var_or_default("SILENWM_BUILD_TYPE", "Release")

build:
    cmake -S . -B "{{build_dir}}" -G Ninja -DCMAKE_INSTALL_PREFIX="{{prefix}}" -DCMAKE_BUILD_TYPE="{{build_type}}" -DSILENWM_BUILD_COMPOSITOR=ON -DSILENWM_BUILD_SHELL=ON -DBUILD_TESTING=ON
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
    export SILENWM_PREFIX="{{prefix}}"
    if [ "${SILENWM_DRY_RUN:-0}" = 1 ]; then
        ./scripts/dependencies/deps.sh dry-run
        ./scripts/nocturne.sh plan "{{prefix}}"
        printf 'Would build, test and install SilenWM under %s.\n' "{{prefix}}"
        exit 0
    fi
    if [ -n "${DESTDIR:-}" ]; then
        ./scripts/dependencies/deps.sh check-build
    else
        ./scripts/install-session.sh preflight "{{build_dir}}" "{{prefix}}"
        if [ "${SILENWM_SKIP_DEPS:-0}" = 1 ]; then just check; else just deps; fi
        ./scripts/nocturne.sh build "{{prefix}}"
    fi
    just test
    ./scripts/install-session.sh install "{{build_dir}}" "{{prefix}}"

uninstall:
    ./scripts/install-session.sh uninstall "{{build_dir}}" "{{prefix}}"

clean:
    cmake --build "{{build_dir}}" --target clean

debug:
    SILENWM_BUILD_TYPE=Debug just build
    SILENWM_DEBUG=1 ./scripts/dev-session.sh "{{build_dir}}"
