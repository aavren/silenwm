#!/usr/bin/env bash
set -euo pipefail

here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
mode=${1:-check}
[[ $mode == check || $mode == check-build || $mode == install || $mode == plan || $mode == dry-run ]] || exit 2
os_release=${SILENWM_OS_RELEASE:-/etc/os-release}
if [[ $mode == install && $os_release != /etc/os-release ]]; then
    printf '%s\n' 'Package installation requires the host /etc/os-release.' >&2
    exit 2
fi
source "$here/managers.sh"
# Read metadata without executing the release file.
read_os() {
    awk -v key="$1" 'index($0, key "=") == 1 {sub(/^[^=]*=/, ""); gsub(/"/, ""); print; exit}' "$os_release"
}
family=unknown
unsupported=
distribution=$(read_os ID)
case $distribution in
    rhel|centos|rocky|almalinux|ol|oraclelinux|scientific) unsupported=1 ;;
esac
if [[ -z $unsupported ]]; then
    for candidate in "$distribution" $(read_os ID_LIKE); do
        if select_manager "$candidate"; then break; fi
    done
fi
if [[ $family == unknown && $mode != plan && -z $unsupported ]]; then
    for entry in 'fedora:dnf5' 'fedora:dnf' 'debian:apt-get' 'arch:pacman' 'suse:zypper' \
                 'void:xbps-install' 'alpine:apk' 'gentoo:emerge' 'nixos:nix'; do
        if command -v "${entry#*:}" >/dev/null; then select_manager "${entry%:*}"; break; fi
    done
fi
printf 'Distribution: %s %s (%s, package manager: %s, %s, %s)\n' \
    "$distribution" "$(read_os VERSION_ID)" "$family" "${manager:-unavailable}" \
    "$(uname -m)" "$(getconf GNU_LIBC_VERSION 2>/dev/null || printf 'non-glibc or unknown')"
if [[ -n $unsupported ]]; then
    printf '%s\n' 'This Red Hat family distribution is not supported. Use Fedora, Silen Linux or Nobara.' >&2
    exit 1
fi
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
    printf '#include <algorithm>\n#include <array>\n#include <expected>\nstd::expected<int, int> value(1);\nstatic_assert(std::ranges::contains(std::array{1}, 1));\n' |
        "${CXX:-c++}" -std=c++23 -x c++ -fsyntax-only -
}
has_wlroots() {
    has_module 'wlroots-0.20 >= 0.20' 'wlroots-0.20 < 0.21' &&
        [[ $(pkg-config --variable=have_xwayland wlroots-0.20) != false ]]
}
has_protocol() {
    local directory protocol
    directory=$(pkg-config --variable=pkgdatadir "$1") || return 1
    [[ -n $directory ]] || return 1
    shift
    for protocol; do [[ -r $directory/$protocol ]] || return 1; done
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
has_data_file() {
    local directory
    local paths="${XDG_DATA_HOME:-$HOME/.local/share}:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
    local IFS=:
    for directory in $paths; do
        [[ -r $directory/$1 ]] && return 0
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
need zlib has_module zlib
need drm has_module libdrm
need wayland has_module 'wayland-client >= 1.22' wayland-server wayland-scanner
need protocols has_protocol wayland-protocols stable/xdg-shell/xdg-shell.xml \
    unstable/pointer-constraints/pointer-constraints-unstable-v1.xml \
    unstable/relative-pointer/relative-pointer-unstable-v1.xml \
    staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml \
    staging/ext-image-capture-source/ext-image-capture-source-v1.xml \
    staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1.xml
need xkbcommon has_module xkbcommon
need libinput has_module libinput
need pixman has_module pixman-1
need qt has_module Qt6Gui Qt6Widgets Qt6Network Qt6DBus Qt6Concurrent
if [[ $mode != check-build ]]; then
    need qt-wayland has_qt_plugin platforms 'libqwayland*.so'
    need xwayland command -v Xwayland
    need qt-images has_qt_plugin imageformats 'libqwebp.so'
    need dbus-env command -v dbus-update-activation-environment
    need portal has_data_file dbus-1/services/org.freedesktop.portal.Desktop.service
    need portal-gtk has_data_file xdg-desktop-portal/portals/gtk.portal
    need portal-wlr has_data_file xdg-desktop-portal/portals/wlr.portal
    need pipewire command -v pipewire
    need wireplumber command -v wireplumber
    need slurp command -v slurp
    need pactl command -v pactl
    if ! "$here/../nocturne.sh" find "${SILENWM_PREFIX:-/usr}" >/dev/null; then
        printf '%s\n' 'Nocturne is missing. Checking its pinned build prerequisites.'
        need git command -v git
        need lock command -v flock
        need cargo command -v cargo
        need rustc command -v rustc
        need gtk3 has_module 'gtk+-3.0 >= 3.24'
    fi
fi
need jsoncpp has_module jsoncpp
need tomlplusplus has_module tomlplusplus
need gio command -v gio
need gio-devel has_module gio-2.0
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
[[ $mode == install || $mode == dry-run ]] || exit 1
if [[ $family == unknown ]] || ! command -v "$manager" >/dev/null; then
    printf '%s\n' 'No supported package manager was detected. See docs/dependencies.md for manual setup.' >&2
    exit 1
fi
if [[ $family == nix ]]; then
    printf '%s\n' 'Use the isolated Nix environment in docs/dependencies.md.' >&2
    exit 1
fi
manager_args=()
version=$(read_os VERSION_ID)
# Some Fedora derivatives supply os-release but no distribution-release RPM.
if [[ $family == fedora && $(read_os ID) != fedora && " $(read_os ID_LIKE) " == *' fedora '* &&
      $version =~ ^[0-9]+$ ]]; then
    manager_args+=(--releasever="$version")
fi
packages=()
for name in "${missing[@]}"; do
    package=$(awk -v key="$name" -v col="$column" '$1 == key {print $col; exit}' "$here/packages.tsv")
    if [[ -z $package || $package == - ]] ||
       { [[ $name == wlroots ]] && ! compatible_wlroots_provider; }; then
        printf 'No safe automatic provider for %s on %s. See docs/dependencies.md.\n' "$name" "$family" >&2
        exit 1
    fi
    if [[ $mode == install ]]; then
        IFS='|' read -ra alternatives <<<"$package"
        resolved=
        for candidate in "${alternatives[@]}"; do
            if package_exists "$candidate"; then resolved=$candidate; break; fi
        done
        if [[ -z $resolved ]]; then
            printf 'Could not resolve %s (%s) in the configured repositories.\n' "$name" "$package" >&2
            exit 1
        fi
        package=$resolved
    else
        package=${package%%|*}
    fi
    if [[ " ${packages[*]} " != *" $package "* ]]; then packages+=("$package"); fi
done
build_transaction
printf 'Proposed package transaction: '
printf '%q ' "$manager" "${manager_args[@]}" "${transaction[@]}" "${packages[@]}"
printf '\n'
[[ $mode == dry-run ]] && exit 0
if ! sudo "$manager" "${manager_args[@]}" "${transaction[@]}" "${packages[@]}"; then
    printf '%s\n' 'Package installation failed. Check authorization, connectivity and enabled repositories.' >&2
    exit 1
fi
exec "$0" check
