#!/usr/bin/env bash
set -euo pipefail

readonly repository=https://github.com/aavren/nocturne-launcher.git
readonly revision=871af24c64ce0d265f11dc819d1d5a81bf3d7388
readonly identity=io.instantos.nocturne.launcher
prefix=${2:-/usr}
local_bin=${HOME:?}/.local/bin

compatible() {
    [[ $1 == /* && -f $1 && -x $1 ]] &&
        LC_ALL=C grep -aFq -- "$identity" "$1"
}

locate() {
    local candidate
    for candidate in "$prefix/bin/nocturne-launcher" "$local_bin/nocturne-launcher" \
        "$(command -v nocturne-launcher || true)" /usr/local/bin/nocturne-launcher /usr/bin/nocturne-launcher; do
        if compatible "$candidate"; then printf '%s\n' "$candidate"; return 0; fi
    done
    return 1
}

case ${1:-find} in
    find) locate; exit ;;
    plan)
        if candidate=$(locate); then printf 'Reuse Nocturne at %s\n' "$candidate"
        else printf 'Build Nocturne 0.2.0 (%s) from %s\n' "$revision" "$repository"; fi
        exit ;;
    build) ;;
    *) exit 2 ;;
esac
if candidate=$(locate); then
    printf 'Using compatible Nocturne: %s\n' "$candidate"
    exit
fi
if (( EUID == 0 )); then
    printf '%s\n' 'Build Nocturne as your regular user.' >&2
    exit 1
fi
if [[ -e $local_bin/nocturne-launcher || -L $local_bin/nocturne-launcher ]]; then
    printf 'An unrecognized Nocturne executable already exists at %s. Move it or provide a compatible installation.\n' \
        "$local_bin/nocturne-launcher" >&2
    exit 1
fi
cache="${XDG_CACHE_HOME:-$HOME/.cache}/silenwm/nocturne"
mkdir -p -- "$cache"
exec 9>"$cache/build.lock"
flock 9
if locate >/dev/null; then exit; fi
source="$cache/$revision"
if [[ ! -d $source/.git ]]; then
    checkout=$(mktemp -d "$cache/checkout.XXXXXX")
    trap 'rm -rf -- "$checkout"' EXIT
    git -C "$checkout" init -q
    git -C "$checkout" remote add origin "$repository"
    git -C "$checkout" -c protocol.file.allow=never fetch --depth 1 origin "$revision" ||
        { printf 'Unable to retrieve Nocturne %s from %s\n' "$revision" "$repository" >&2; exit 1; }
    git -C "$checkout" checkout --detach "$revision"
    mv -T -- "$checkout" "$source"
    trap - EXIT
fi
if [[ $(git -C "$source" remote get-url origin) != "$repository" ||
      $(git -C "$source" rev-parse HEAD) != "$revision" ||
      -n $(git -C "$source" status --porcelain --untracked-files=all --ignored) ]]; then
    printf 'The cached Nocturne checkout could not be verified: %s\n' "$source" >&2
    exit 1
fi
target="$cache/target-$revision"
if ! cargo build --locked --release --manifest-path "$source/Cargo.toml" --target-dir "$target"; then
    printf 'Cargo could not build the pinned Nocturne checkout at %s\n' "$source" >&2
    exit 1
fi
binary="$target/release/nocturne-launcher"
compatible "$binary" || { printf '%s\n' 'The built Nocturne executable failed verification.' >&2; exit 1; }
mkdir -p -- "$local_bin"
temp=$(mktemp "$local_bin/.nocturne-launcher.XXXXXX")
trap 'rm -f -- "$temp"' EXIT
install -m 0755 -- "$binary" "$temp"
ln -- "$temp" "$local_bin/nocturne-launcher"
locate >/dev/null
printf 'Installed Nocturne 0.2.0 (%s) at %s\n' "$revision" "$local_bin/nocturne-launcher"
