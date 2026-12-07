#!/bin/sh
set -eu

repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build=${1:-"$repo/build-dev"}
if ! build=$(CDPATH= cd -- "$build" && pwd) || [ ! -x "$build/silen-session" ]; then
    printf '%s\n' 'Build SilenWM with CMake before starting a dev session.' >&2
    exit 1
fi

if [ -z "${SILENWM_CONFIG:-}" ]; then
    config_dir=${XDG_STATE_HOME:-"$HOME/.local/state"}/silenwm/development
    mkdir -p -- "$config_dir"
    SILENWM_CONFIG=$config_dir/config.toml
    if [ ! -e "$SILENWM_CONFIG" ]; then
        (umask 077; set -C; cp -- "$repo/config/silenwm.toml" "$SILENWM_CONFIG") || exit 1
    fi
    export SILENWM_DEV_CONFIG=1
fi

printf 'Nested SilenWM configuration: %s\n' "$SILENWM_CONFIG"
export SILENWM_CONFIG
export XDG_DATA_DIRS="$build/share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
exec "$build/silen-session" --nested
