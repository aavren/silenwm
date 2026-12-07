#!/usr/bin/env bash
# Produce locally reviewable archives. The staged tree is specific to the build host ABI.
set -euo pipefail

if [[ $# != 2 ]]; then
    printf '%s\n' 'Usage: scripts/release-artifacts.sh RELEASE_BUILD OUTPUT_DIRECTORY' >&2
    exit 2
fi
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build=$(realpath -- "$1")
mkdir -p -- "$2"
output=$(realpath -- "$2")
if ! grep -Fxq 'CMAKE_BUILD_TYPE:STRING=Release' "$build/CMakeCache.txt"; then
    printf '%s\n' 'Configure a Release build before preparing archives.' >&2
    exit 1
fi
version=$("$build/silenwm" --version | awk '{print $2}')
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
name=silenwm-$version
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT

# CMake writes its install manifest beside the configured install script. Keep the
# developer's existing install manifest intact when making a release archive.
mkdir "$stage/install"
python3 - "$build" "$stage/install" <<'PY'
from pathlib import Path
import sys

build, temporary = map(Path, sys.argv[1:])
entry = (build / "cmake_install.cmake").read_text()
manifest = str(build / "${CMAKE_INSTALL_MANIFEST}")
(temporary / "cmake_install.cmake").write_text(
    entry.replace(manifest, str(temporary / "${CMAKE_INSTALL_MANIFEST}")))
PY
DESTDIR="$stage/root" cmake --install "$stage/install" --prefix /usr
[[ -x $stage/root/usr/bin/silen-session &&
   -r $stage/root/usr/share/xdg-desktop-portal/silenwm-portals.conf ]]

epoch=${SOURCE_DATE_EPOCH:-$(git -C "$root" show -s --format=%ct HEAD)}
tar_options=(--sort=name "--mtime=@$epoch" --owner=0 --group=0 --numeric-owner)
# Accept project files from the current checkout, including pending additions. Exclude local configuration and build output.
git -C "$root" ls-files -z --cached --others --exclude-standard -- \
    .gitattributes .gitignore .github CMakeLists.txt justfile '*.md' 'LICENSE*' 'COPYING*' assets cmake config docs include scripts src tests |
    sort -zu | while IFS= read -r -d '' path; do
        if [[ -f $root/$path || -L $root/$path ]]; then printf '%s\0' "$path"; fi
    done > "$stage/sources"
tar "${tar_options[@]}" --null --no-recursion -C "$root" --transform="s,^,$name/," \
    -T "$stage/sources" -cf - | gzip -n > "$stage/$name-source.tar.gz"
staged="$name-staged-$(uname -m).tar.gz"
tar "${tar_options[@]}" -C "$stage/root" -cf - usr | gzip -n > "$stage/$staged"
(cd "$stage" && sha256sum "$name-source.tar.gz" "$staged") > "$stage/$name-SHA256SUMS"
for file in "$name-source.tar.gz" "$staged" "$name-SHA256SUMS"; do
    install -m 0644 -- "$stage/$file" "$output/$file"
done
printf 'Prepared local SilenWM archives in %s\n' "$output"
