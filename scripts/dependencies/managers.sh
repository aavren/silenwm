# shellcheck shell=bash
select_manager() {
    case $1 in
        fedora|rhel|centos|silen|rocky|almalinux) family=fedora; column=2; manager=dnf
            if command -v dnf5 >/dev/null; then manager=dnf5; fi ;;
        arch|manjaro|endeavouros|cachyos) family=arch; column=3; manager=pacman ;;
        debian|ubuntu|linuxmint|pop) family=debian; column=4; manager=apt-get ;;
        suse|opensuse*) family=suse; column=5; manager=zypper ;;
        void) family=void; column=6; manager=xbps-install ;;
        alpine) family=alpine; column=7; manager=apk ;;
        gentoo) family=gentoo; column=8; manager=emerge ;;
        nixos) family=nix; column=9; manager=nix ;;
        *) return 1 ;;
    esac
}

package_exists() {
    local package=$1
    case $family in
        fedora)
            local providers
            providers=$("$manager" "${manager_args[@]}" -q repoquery --whatprovides "$package") && [[ -n $providers ]] ;;
        arch) pacman -Si "$package" >/dev/null ;;
        debian) apt-cache show "$package" 2>/dev/null | awk '/^Package:/ { found=1 } END { exit !found }' ;;
        suse) zypper -q --non-interactive search --match-exact --type package "$package" |
            awk -F'|' -v name="$package" '$2 ~ "^[[:space:]]*" name "[[:space:]]*$" { found=1 } END { exit !found }' ;;
        void) xbps-query -R "$package" >/dev/null ;;
        alpine) apk search --exact "$package" | awk 'NF { found=1 } END { exit !found }' ;;
        gentoo) emerge --pretend --oneshot "$package" >/dev/null ;;
        *) return 1 ;;
    esac
}

build_transaction() {
    case $family in
        arch) transaction=(-S --needed) ;;
        void) transaction=() ;;
        alpine) transaction=(add) ;;
        gentoo) transaction=(--ask --oneshot) ;;
        *) transaction=(install) ;;
    esac
}

compatible_wlroots_provider() {
    # Never install an unversioned package on top of another installed wlroots ABI.
    case $family in
        arch|debian) return 0 ;;
        fedora)
            if pkg-config --list-all 2>/dev/null |
                awk '$1 ~ /^wlroots($|-[0-9])/ && $1 != "wlroots-0.20" {other=1} END {exit !other}'; then
                return 1
            fi
            return 0 ;;
        *) return 1 ;;
    esac
}
