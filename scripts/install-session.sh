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
printf 'Installed SilenWM under %s. Select SilenWM at your next login.\n' "$prefix"
