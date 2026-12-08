#!/usr/bin/env python3
"""Check staged session content, package mappings and startup selection."""

from importlib.machinery import SourceFileLoader
from importlib.util import module_from_spec, spec_from_loader
import os
from pathlib import Path
import subprocess
import sys
import tempfile


source, build = map(Path, sys.argv[1:3])
with tempfile.TemporaryDirectory(prefix="silenwm-install-test-") as directory:
    root = Path(directory)
    dest = root / "dest"
    env = dict(os.environ, DESTDIR=str(dest))
    # CMake writes its manifest into the build directory. Use a configured copy
    # so a concurrent or earlier system installation retains its own manifest.
    clone = root / "cmake"
    clone.mkdir()
    original_script = (build / "cmake_install.cmake").read_text()
    script = clone / "cmake_install.cmake"
    for component in ("shell", "panel", "launcher", "settings"):
        target = clone / "src" / component
        target.mkdir(parents=True)
        for file in ("cmake_install.cmake",):
            data = (build / "src" / component / file).read_text()
            (target / file).write_text(data)
        original_script = original_script.replace(str(build / "src" / component / "cmake_install.cmake"),
                                                  str(target / "cmake_install.cmake"))
    script.write_text(original_script.replace(str(build / "${CMAKE_INSTALL_MANIFEST}"),
                                              str(clone / "${CMAKE_INSTALL_MANIFEST}")))
    subprocess.run(["cmake", "--install", clone, "--prefix", "/silen-test"], env=env, check=True)
    subprocess.run(["cmake", "--install", clone, "--prefix", "/silen-test"], env=env, check=True)
    prefix = dest / "silen-test"
    for name in ("silenwm", "silenctl", "silen-panel", "silen-launcher", "silen-settings", "silen-session", "silen-autostart"):
        assert os.access(prefix / "bin" / name, os.X_OK), name
    session = prefix / "share/wayland-sessions/silenwm.desktop"
    assert "Exec=silen-session" in session.read_text()
    assert (prefix / "share/applications/silen-settings.desktop").is_file()
    assert (prefix / "share/icons/hicolor/scalable/apps/silen-settings.svg").is_file()
    portals = prefix / "share/xdg-desktop-portal/silenwm-portals.conf"
    assert "org.freedesktop.impl.portal.ScreenCast=wlr" in portals.read_text()
    assert "org.freedesktop.impl.portal.Screenshot=wlr" in portals.read_text()
    session_target = prefix / "lib/systemd/user/silenwm-session.target"
    target_text = session_target.read_text()
    assert "BindsTo=graphical-session.target" in target_text
    assert "After=graphical-session.target" in target_text
    assert (prefix / "share/doc/silenwm/README.md").is_file()
    assert (prefix / "share/doc/silenwm/docs/settings.md").is_file()
    for binary in ("silenwm", "silenctl", "silen-settings"):
        assert "1.0.0" in subprocess.check_output([prefix / "bin" / binary, "--version"], text=True, cwd=root)
    user_file = prefix / "share/silenwm/user.toml"
    user_file.write_text("custom")
    manifest = clone / "install_manifest.txt"
    assert manifest.is_file()
    subprocess.run(["cmake", f"-DMANIFEST={manifest}", "-DPREFIX=/silen-test", "-P",
                    source / "cmake/uninstall.cmake"], env=env, check=True)
    assert user_file.read_text() == "custom"
    assert not session.exists()
    assert not (prefix / "bin/silen-session").exists()
    assert not portals.exists()
    assert not session_target.exists()
    mappings = {
        ("silen", "fedora"): "pkgconfig(wlroots-0.20)",
        ("nobara", "fedora"): "pkgconfig(wlroots-0.20)",
        ("arch", ""): "wlroots0.20",
        ("garuda", "arch"): "wlroots0.20",
        ("ubuntu", "debian"): "libwlroots-0.20-dev",
        ("opensuse-tumbleweed", "suse"): "wlroots-devel",
        ("void", ""): "wlroots0.20-devel",
        ("alpine", ""): "wlroots0.20-dev",
        ("gentoo", ""): "-",
        ("nixos", ""): "wlroots_0_20",
    }
    fixture = root / "os-release"
    for (distribution, hint), package in mappings.items():
        fixture.write_text(f'ID={distribution}\nID_LIKE="{hint}"\n')
        result = subprocess.check_output([source / "scripts/dependencies/deps.sh", "plan"],
                                         env=dict(os.environ, SILENWM_OS_RELEASE=str(fixture)), text=True)
        assert f"wlroots {package}\n" in result
        assert "protocols " in result and "qt " in result and "portal-wlr " in result
    fixture.write_text('ID=rocky\nID_LIKE="rhel centos fedora"\n')
    unsupported = subprocess.run([source / "scripts/dependencies/deps.sh", "plan"],
                                 env=dict(os.environ, SILENWM_OS_RELEASE=str(fixture)),
                                 check=False, capture_output=True, text=True)
    assert unsupported.returncode != 0 and "not supported" in unsupported.stderr
    fake_home = root / "home"
    bin_dir = fake_home / ".local/bin"
    bin_dir.mkdir(parents=True)
    fake_nocturne = bin_dir / "nocturne-launcher"
    fake_nocturne.write_text("#!/bin/sh\n# io.instantos.nocturne.launcher\nexit 99\n")
    fake_nocturne.chmod(0o755)
    launcher_env = dict(os.environ, HOME=str(fake_home), XDG_CACHE_HOME=str(root / "cache"))
    detect = [source / "scripts/nocturne.sh"]
    assert subprocess.check_output(detect + ["find", str(root)], env=launcher_env, text=True).strip() == str(fake_nocturne)
    assert "Reuse Nocturne" in subprocess.check_output(detect + ["plan", str(root)], env=launcher_env, text=True)
    assert not (root / "cache").exists()
    assert "Using compatible Nocturne" in subprocess.check_output(detect + ["build", str(root)], env=launcher_env, text=True)
    fake_nocturne.write_text("#!/bin/sh\nexit 99\n")
    failure = subprocess.run(detect + ["find", str(root)], env=dict(launcher_env, PATH="/usr/bin:/bin"),
                             check=False, capture_output=True)
    if not any((Path(directory) / "nocturne-launcher").exists() for directory in ("/usr/bin", "/usr/local/bin")):
        assert failure.returncode != 0
    blocked = subprocess.run(detect + ["build", str(root)], env=dict(launcher_env, PATH="/usr/bin:/bin"),
                             check=False, capture_output=True, text=True)
    if os.getuid() != 0 and not any((Path(directory) / "nocturne-launcher").exists()
                                   for directory in ("/usr/bin", "/usr/local/bin")):
        assert blocked.returncode != 0 and "unrecognized Nocturne" in blocked.stderr
    loader = SourceFileLoader("autostart", str(source / "scripts/silen-autostart"))
    spec = spec_from_loader(loader.name, loader)
    autostart = module_from_spec(spec)
    loader.exec_module(autostart)
    user = root / "user"
    system = root / "system"
    user.mkdir()
    system.mkdir()
    (system / "masked.desktop").write_text("[Desktop Entry]\nType=Application\nExec=masked\n")
    (user / "masked.desktop").write_text("[Desktop Entry]\nHidden=true\n")
    (system / "duplicate.desktop").write_text("[Desktop Entry]\nType=Application\nExec=duplicate\n")
    (system / "alien.desktop").write_text("[Desktop Entry]\nType=Application\nOnlyShowIn=Other;\nExec=x\n")
    (system / "valid.desktop").write_text("[Desktop Entry]\nType=Application\nOnlyShowIn=SilenWM;\nExec=valid\n")
    explicit = "gio launch /apps/duplicate.desktop"
    commands, entries = autostart.plan([explicit, explicit, "disabled", "silen-panel"], ["disabled"],
                                      [user, system], {"SilenWM"})
    assert commands == [explicit] and entries == [system / "valid.desktop"]
