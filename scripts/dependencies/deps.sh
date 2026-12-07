#!/usr/bin/env bash
set -euo pipefail

here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
mode=${1:-check}
[[ $mode == check || $mode == check-build || $mode == install || $mode == plan ]] || exit 2
os_release=${SILENWM_OS_RELEASE:-/etc/os-release}
if [[ $mode == install && $os_release != /etc/os-release ]]; then
    printf '%s\n' 'Package installation requires the host /etc/os-release.' >&2
    exit 2
fi
# os-release is shell-compatible. Only source the system file.
read_os() {
    awk -v key="$1" 'index($0, key "=") == 1 {sub(/^[^=]*=/, ""); gsub(/"/, ""); print; exit}' "$os_release"
}
family=unknown
for id in $(read_os ID) $(read_os ID_LIKE); do
    case $id in
        fedora|rhel|centos) family=fedora; column=2; manager=dnf; command -v dnf5 >/dev/null && manager=dnf5; break ;;
        arch|manjaro) family=arch; column=3; manager=pacman; break ;;
        debian|ubuntu) family=debian; column=4; manager=apt-get; break ;;
        suse|opensuse*) family=suse; column=5; manager=zypper; break ;;
        void) family=void; column=6; manager=xbps-install; break ;;
    esac
done
printf 'Distribution: %s (%s, package manager: %s)\n' "$(read_os ID)" "$family" "${manager:-unavailable}"
if [[ $mode == plan ]]; then
    [[ $family != unknown ]] || exit 1
    awk -v col="$column" '!/^#/ && NF {print $1, $col}' "$here/packages.tsv"
    exit
fi

if (( EUID == 0 )) && [[ $mode == install ]]; then
    printf '%s\n' 'Run just install or just deps as your regular user.' >&2
    exit 1
fi

missing=()
need() { local name=$1; shift; "$@" >/dev/null 2>&1 || missing+=("$name"); }
has_module() { pkg-config --exists "$@"; }
has_cc() { printf 'int main(void) { return 0; }\n' | "${CC:-cc}" -x c -fsyntax-only -; }
has_cxx() {
    printf '#include <expected>\nstd::expected<int, int> value(1);\n' |
        "${CXX:-c++}" -std=c++23 -x c++ -fsyntax-only -
}
has_wlroots() {
    has_module 'wlroots-0.20 >= 0.20' 'wlroots-0.20 < 0.21' &&
        [[ $(pkg-config --variable=have_xwayland wlroots-0.20) != false ]]
}
has_protocol() {
    local directory
    directory=$(pkg-config --variable=pkgdatadir "$1") && [[ -n $directory && -r $directory/$2 ]]
}
has_qt_plugin() {
    local plugins directory file
    plugins=$(pkg-config --variable=pluginsdir Qt6Core) || return 1
    if [[ -z $plugins ]]; then plugins=$(qtpaths6 --plugin-dir 2>/dev/null || qtpaths --plugin-dir) || return 1; fi
    for directory in "${QT_PLUGIN_PATH:-}"; do
        [[ -n $directory ]] && plugins="$plugins:$directory"
    done
    local IFS=:
    for directory in $plugins; do
        for file in "$directory/$1/"$2; do
            [[ -f $file ]] && return 0
        done
    done
    return 1
}
need cc has_cc
need cxx has_cxx
has_cmake() {
    local version
    version=$(cmake --version | awk 'NR == 1 {print $3}')
    [[ -n $version && $(printf '%s\n' 3.25 "$version" | sort -V | head -n 1) == 3.25 ]]
}
need cmake has_cmake
need ninja command -v ninja
need pkgconfig command -v pkg-config
need wlroots has_wlroots
need wayland has_module 'wayland-client >= 1.22' wayland-server wayland-scanner
need protocols has_protocol wayland-protocols stable/xdg-shell/xdg-shell.xml
need wlr-protocols has_protocol wlr-protocols unstable/wlr-layer-shell-unstable-v1.xml
need xkbcommon has_module xkbcommon
need libinput has_module libinput
need pixman has_module pixman-1
need qt has_module Qt6Gui Qt6Widgets Qt6Network Qt6DBus Qt6Concurrent
if [[ $mode != check-build ]]; then
    need qt-wayland has_qt_plugin platforms 'libqwayland*.so'
    need xwayland command -v Xwayland
    need qt-images has_qt_plugin imageformats 'libqwebp.so'
fi
need jsoncpp has_module jsoncpp
need tomlplusplus has_module tomlplusplus
need gio command -v gio
need python python3 -c "import tomllib"

if (( ${#missing[@]} == 0 )); then
    if [[ $mode == check-build ]]; then
        printf '%s\n' 'Build dependencies are available.'
    else
        printf '%s\n' 'Build and desktop dependencies are available.'
    fi
    exit
fi
printf 'Missing capabilities: %s\n' "${missing[*]}" >&2
[[ $mode == install ]] || exit 1
if [[ $family == unknown ]] || ! command -v "$manager" >/dev/null; then
    printf '%s\n' 'No supported package manager was detected. See docs/dependencies.md for manual setup.' >&2
    exit 1
fi
packages=()
for name in "${missing[@]}"; do
    package=$(awk -v key="$name" -v col="$column" '$1 == key {print $col; exit}' "$here/packages.tsv")
    if [[ -z $package || $package == - ]]; then
        printf 'No package mapping for %s on %s. See docs/dependencies.md.\n' "$name" "$family" >&2
        exit 1
    fi
    packages+=("$package")
done
# Versioned providers are needed so a transaction never changes the host wlroots ABI.
if [[ " ${missing[*]} " == *' wlroots '* ]]; then
    case $family in
        fedora) "$manager" repoquery --whatprovides 'pkgconfig(wlroots-0.20)' | grep '^wlroots' >/dev/null ;;
        arch) pacman -Si wlroots0.20 >/dev/null ;;
        debian) apt-cache show libwlroots-0.20-dev >/dev/null ;;
        *) false ;;
    esac || {
        printf '%s\n' 'No verified wlroots 0.20 provider was found. See docs/dependencies.md for the isolated build option.' >&2
        exit 1
    }
fi
case $family in
    arch) transaction=(-S --needed) ;;
    *) transaction=(install); [[ $family != void ]] || transaction=() ;;
esac
printf 'Proposed package transaction: '
printf '%q ' "$manager" "${transaction[@]}" "${packages[@]}"
printf '\n'
if ! sudo "$manager" "${transaction[@]}" "${packages[@]}"; then
    printf '%s\n' 'Package installation failed. Check authorization, connectivity and enabled repositories.' >&2
    exit 1
fi
exec "$0" check
