#!/usr/bin/env bash
set -euo pipefail
action=$1
build=$2
prefix=${3%/}
manifest="$build/install_manifest.txt"
[[ $prefix == /* && $prefix != *'/../'* && $prefix != */.. ]] || {
    printf '%s\n' 'Choose an absolute installation prefix below /.' >&2
    exit 2
}

if [[ $action == preflight ]]; then
    target=$(realpath -m -- "$prefix")
    while [[ ! -e $target && $target != / ]]; do target=$(dirname -- "$target"); done
    if command -v findmnt >/dev/null; then
        options=$(findmnt -rn -o OPTIONS --target "$target" || true)
        if [[ ",$options," == *,ro,* ]]; then
            printf 'The installation prefix %s is read-only. Use an isolated writable prefix or DESTDIR.\n' "$prefix" >&2
            exit 1
        fi
    fi
    exit 0
fi
if [[ -n ${DESTDIR:-} ]]; then
    case $action in
        install) cmake --install "$build" --prefix "$prefix" ;;
        uninstall) cmake -DMANIFEST="$manifest" -DPREFIX="$prefix" -P cmake/uninstall.cmake ;;
    esac
    exit
fi

system_manifest="$prefix/share/silenwm/install_manifest.txt"
privileged=()
if [[ ! -w $prefix ]]; then
    sudo -v || { printf '%s\n' 'System installation requires authorization.' >&2; exit 1; }
    privileged=(sudo --)
fi
if [[ $action == uninstall ]]; then
    "${privileged[@]}" cmake -DMANIFEST="$system_manifest" -DPREFIX="$prefix" -P cmake/uninstall.cmake
    "${privileged[@]}" rm -- "$system_manifest"
    exit
fi

stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
DESTDIR="$stage" cmake --install "$build" --prefix "$prefix"
while IFS= read -r path || [[ -n $path ]]; do
    [[ $path == "$prefix/"* && $path != *'/../'* && -f $stage$path && ! -L $stage$path ]] || exit 1
    mode=0644
    if [[ -x $stage$path ]]; then mode=0755; fi
    "${privileged[@]}" install -D -m "$mode" -- "$stage$path" "$path"
done < "$manifest"
"${privileged[@]}" install -D -m 0644 -- "$manifest" "$system_manifest"
for executable in silenwm silenctl silen-panel silen-launcher silen-settings silen-session silen-autostart; do
    if [[ ! -x $prefix/bin/$executable ]]; then
        printf 'Installed executable could not be verified: %s\n' "$prefix/bin/$executable" >&2
        exit 1
    fi
done
if [[ ! -r $prefix/share/wayland-sessions/silenwm.desktop || ! -r $prefix/share/applications/silen-settings.desktop ||
      ! -r $prefix/share/xdg-desktop-portal/silenwm-portals.conf || ! -r $prefix/share/silenwm/silenwm.toml ||
      ! -r $prefix/lib/systemd/user/silenwm-session.target ]]; then
    printf '%s\n' 'Installed desktop entries, portal routing or session resources could not be verified.' >&2
    exit 1
fi
printf 'Installed %s under %s. Select SilenWM at your next login.\n' "$("$prefix/bin/silenwm" --version)" "$prefix"
