#!/usr/bin/env python3
"""Exercise the built compositor through silenctl in an isolated runtime directory."""

import argparse
import json
import os
from pathlib import Path
import signal
import shlex
import shutil
import socket
import subprocess
import struct
import zlib
import tempfile
import time


def wait_for(check, description, compositor):
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        if compositor.poll() is not None:
            raise RuntimeError(f"SilenWM exited while waiting for {description}")
        if result := check():
            return result
        time.sleep(0.05)
    raise RuntimeError(f"Timed out waiting for {description}")


def make_wallpaper(path):
    def chunk(name, data):
        return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))

    path.parent.mkdir(parents=True)
    pixels = b"".join(b"\0" + b"\x10\x40\x70" * 16 for _ in range(16))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" +
                     chunk(b"IHDR", struct.pack(">IIBBBBB", 16, 16, 8, 2, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(pixels)) + chunk(b"IEND", b""))


def send_request(path, command):
    with socket.socket(socket.AF_UNIX) as peer:
        peer.settimeout(4)
        peer.connect(str(path))
        with peer.makefile("rb") as stream:
            assert json.loads(stream.readline())["type"] == "state"
            payload = (json.dumps(command) + "\n").encode()
            peer.sendall(payload[:4])
            peer.sendall(payload[4:])
            while line := stream.readline():
                reply = json.loads(line)
                if "ok" in reply:
                    return reply
    raise RuntimeError(f"No reply for {command['command']}")


def panel_process(compositor):
    task_dir = Path(f"/proc/{compositor.pid}/task/{compositor.pid}")
    for child in (task_dir / "children").read_text().split():
        try:
            if Path(f"/proc/{child}/comm").read_text().strip() == "silen-panel":
                return int(child)
        except FileNotFoundError:
            continue


def idle_sample(compositor):
    ids = [compositor.pid, panel_process(compositor)]
    ids = [pid for pid in ids if pid]
    hz = os.sysconf("SC_CLK_TCK")

    def snapshot(pid):
        stat = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[-1].split()
        return int(stat[11]) + int(stat[12]), int(stat[21]) * os.sysconf("SC_PAGE_SIZE")

    before = [snapshot(pid) for pid in ids]
    start = time.monotonic()
    time.sleep(5)
    elapsed = time.monotonic() - start
    for pid, (ticks, _rss) in zip(ids, before):
        after, rss = snapshot(pid)
        name = Path(f"/proc/{pid}/comm").read_text().strip()
        print(f"{name} PID {pid}: {(after - ticks) * 100 / hz / elapsed:.2f}% CPU, {rss / 1024 / 1024:.1f} MiB RSS "
              f"over {elapsed:.1f} seconds")


def smoke(args):
    build = args.build_dir.resolve()
    env = dict(os.environ, WLR_BACKENDS=args.backend, WLR_RENDERER="pixman",
               SILENWM_DISABLE_XWAYLAND="0" if args.xwayland else "1", SILENWM_NESTED="1")
    for variable in ("WAYLAND_SOCKET", "DISPLAY", "SILENWM_SOCKET"):
        env.pop(variable, None)
    if args.backend == "wayland":
        parent = env.get("WAYLAND_DISPLAY")
        if not parent:
            raise RuntimeError("The nested test requires WAYLAND_DISPLAY")
        if not os.path.isabs(parent):
            env["WAYLAND_DISPLAY"] = str(Path(env["XDG_RUNTIME_DIR"]) / parent)
        env["WLR_WL_OUTPUTS"] = "1"
    else:
        env.pop("WAYLAND_DISPLAY", None)
        env["WLR_HEADLESS_OUTPUTS"] = "1"

    with tempfile.TemporaryDirectory(prefix="silenwm-smoke-") as directory:
        runtime = Path(directory)
        config = runtime / "config.toml"
        startup = "[startup]\napplications = []\n"
        pristine = startup + "[layout]\n"
        config.write_text(pristine)
        env.update(XDG_RUNTIME_DIR=directory, HOME=str(runtime / "home"), XDG_DATA_HOME=str(runtime / "data"),
                   XDG_CONFIG_HOME=str(runtime / "config"), XDG_CACHE_HOME=str(runtime / "cache"),
                   XDG_STATE_HOME=str(runtime / "state"), SILENWM_CONFIG=str(config))
        data = build / "share" if (build / "share").is_dir() else build.parent / "share"
        env["XDG_DATA_DIRS"] = str(data) + ":" + env.get("XDG_DATA_DIRS", "/usr/local/share:/usr/share")
        image = runtime / "home/Pictures/Wallpapers/Smoke.png"
        make_wallpaper(image)
        nocturne_fixture = False
        has_nocturne = shutil.which("nocturne-launcher", path=env["PATH"]) is not None
        if args.shell:
            fixture_bin = runtime / "bin"
            fixture_bin.mkdir()
            for name in ("kitty", "foot"):
                wrapper = fixture_bin / name
                original = shutil.which(name, path=env["PATH"])
                with wrapper.open("w") as script:
                    script.write("#!/bin/sh\n")
                    if original:
                        script.write(f'if [ "$#" -gt 0 ]; then exec {shlex.quote(original)} "$@"; fi\n')
                    script.write(f'printf "%s" "$WAYLAND_DISPLAY" > {shlex.quote(str(runtime / (name + ".started")))}\n')
                wrapper.chmod(0o755)
            env["PATH"] = str(fixture_bin) + ":" + env["PATH"]
            apps = runtime / "data/applications"
            apps.mkdir(parents=True)
            (apps / "silen-test-editor.desktop").write_text(
                "[Desktop Entry]\nType=Application\nName=Test Text Editor\nExec=/bin/true %f\nMimeType=text/plain;\n")
            (apps / "mimeinfo.cache").write_text("[MIME Cache]\ntext/plain=silen-test-editor.desktop;\n")
        gtk_available = args.shell and subprocess.run(["python3", "-c",
            "import gi; gi.require_version('Gtk', '3.0'); from gi.repository import Gtk"],
            capture_output=True, env=env).returncode == 0
        if gtk_available and not has_nocturne:
            fixture = runtime / "bin/nocturne-launcher"
            shutil.copyfile(Path(__file__).with_name("nocturne-fixture.py"), fixture)
            fixture.chmod(0o755)
            env["PATH"] = str(fixture.parent) + ":" + env["PATH"]
            nocturne_fixture = True
            has_nocturne = True
        executable = build / ("silen-session" if args.shell else "silenwm")
        with (runtime / "compositor.log").open("w+") as log:
            compositor = subprocess.Popen([executable], env=env, stdout=log,
                                          stderr=subprocess.STDOUT, start_new_session=True)
            socket_path = None
            def ready_socket():
                return next(iter(runtime.glob("silenwm-ipc-*.sock")), None)

            def ctl(*command, expected=0):
                result = subprocess.run([build / "silenctl", "--socket", str(socket_path), *command],
                                        env=env, capture_output=True, text=True, timeout=6)
                if result.returncode != expected:
                    raise RuntimeError(f"silenctl {' '.join(command)}: {result.stderr.strip()}")
                return json.loads(result.stdout) if expected == 0 else None

            def state():
                return ctl("state")

            def verify_capture():
                client = Path(args.capture_probe) if args.capture_probe else build / "silenwm-screencopy-test"
                if not client.is_file():
                    if args.capture_probe:
                        raise RuntimeError(f"Missing capture probe {client}")
                    return
                snapshot = state()
                assert snapshot["screencopy"] and snapshot["image_copy_capture"]
                frames = subprocess.check_output([client], text=True, timeout=8,
                    env=dict(env, WAYLAND_DISPLAY=snapshot["wayland_socket"])).splitlines()
                expected = [f'{o["pixel_width"]}x{o["pixel_height"]}' for o in snapshot["outputs"]]
                assert sorted(frames) == sorted(expected * 3), (frames, expected)

            try:
                socket_path = wait_for(ready_socket, "IPC socket", compositor)
                compositor_pid = int(socket_path.name.removeprefix("silenwm-ipc-").removesuffix(".sock"))
                if compositor_pid != compositor.pid:
                    class CompositorProcess:
                        pid = compositor_pid

                    compositor_process = CompositorProcess()
                else:
                    compositor_process = compositor
                assert len(state()["outputs"]) == 1
                if args.xwayland:
                    assert state()["xwayland"]
                with socket.socket(socket.AF_UNIX) as peer:
                    peer.settimeout(4)
                    peer.connect(str(socket_path))
                    with peer.makefile("rb") as stream:
                        assert json.loads(stream.readline())["type"] == "state"
                        peer.sendall(b'[]\n{"command":"focus_window","id":"invalid"}\n')
                        assert json.loads(stream.readline())["ok"] is False
                        assert json.loads(stream.readline())["ok"] is False
                        peer.sendall(b'{"command":"get_state"}\n')
                        assert json.loads(stream.readline())["type"] == "state"
                ctl("focus-workspace", "1")
                assert state()["outputs"][0]["active_workspace"] == 1
                ctl("focus-workspace", "0")

                config.write_text("[layout")
                ctl("reload-config", expected=1)
                assert state()["config_valid"]
                config.write_text(pristine)
                ctl("reload-config")

                settings = send_request(socket_path, {"command": "get_settings"})
                assert settings["ok"] and settings["settings"]["layout"]["inner_gap"] == 6
                bad = send_request(socket_path, {"command": "set_settings", "changes": {"layout": {"inner_gap": -4}}})
                assert not bad["ok"] and state()["settings"]["layout"]["inner_gap"] == 6
                good = send_request(socket_path, {"command": "set_settings", "changes": {"layout": {"inner_gap": 7}}})
                assert good["ok"] and state()["settings"]["layout"]["inner_gap"] == 7
                assert state()["config_valid"]
                config.write_text(pristine)
                wait_for(lambda: state()["settings"]["layout"]["inner_gap"] == 6, "externally edited configuration", compositor)
                if args.shell:
                    panel = build / "silen-panel"
                    launcher = build / "silen-launcher"
                    if not panel.is_file() or not launcher.is_file():
                        raise RuntimeError("The shell test requires both shell executables")
                    output = state()["outputs"][0]
                    before = dict(output, x=output["position_x"], y=output["position_y"],
                                  width=output["pixel_width"], height=output["pixel_height"])

                    def panel_reserved_space():
                        snapshot = state()
                        layers = {item["namespace"]: item for item in snapshot["layer_surfaces"]}
                        panel_layer = layers.get("silen-panel")
                        if not panel_layer:
                            return None
                        assert panel_layer["exclusive_zone"] == 28
                        assert panel_layer["x"] == before["x"] and panel_layer["width"] == before["width"]
                        assert panel_layer["y"] == before["y"]
                        output = snapshot["outputs"][0]
                        assert output["height"] == before["height"] - 28
                        assert output["y"] == before["y"] + 28
                        assert "silen-dock" not in layers
                        assert output["width"] == before["width"]
                        assert output["x"] == before["x"]
                        return output

                    with_panel = wait_for(panel_reserved_space, "the panel exclusive zone", compositor)
                    old_panel = wait_for(lambda: panel_process(compositor_process), "managed panel process", compositor)
                    os.kill(old_panel, signal.SIGTERM)
                    wait_for(lambda: (pid := panel_process(compositor_process)) and pid != old_panel,
                             "automatic panel recovery", compositor)
                    wait_for(panel_reserved_space, "restarted shell reservations", compositor)
                    if args.idle:
                        idle_sample(compositor_process)
                    settings_probe = build / "silenwm-settings-ui-test"
                    if settings_probe.is_file():
                        subprocess.run([settings_probe], check=True, timeout=12,
                                       env=dict(env, SILENWM_SOCKET=str(socket_path), QT_QPA_PLATFORM="offscreen"))
                        wait_for(lambda: any(item["namespace"] == "silen-panel" and item["exclusive_zone"] == 33
                                             for item in state()["layer_surfaces"]),
                                 "Settings panel-height control to change the exclusive zone", compositor)
                        print("Verified graphical Settings changes, error rollback, and About diagnostics")
                        assert state()["settings"]["keybindings"]["terminal_command"] == "foot"
                        assert "text/plain=silen-test-editor.desktop" in (
                            runtime / "config/mimeapps.list").read_text()
                        ctl("open-terminal")
                        marker = runtime / "foot.started"
                        expected_display = state()["wayland_socket"]
                        wait_for(lambda: marker.is_file() and marker.read_text() == expected_display,
                                 "the selected terminal to start on SilenWM", compositor)
                    assert send_request(socket_path, {"command": "set_settings", "changes": {
                        "keybindings": {"terminal_command": "auto"}}})["ok"]
                    ctl("open-terminal")
                    marker = runtime / "kitty.started"
                    expected_display = state()["wayland_socket"]
                    wait_for(lambda: marker.is_file() and marker.read_text() == expected_display,
                             "an automatically detected terminal to start on SilenWM", compositor)
                    print("Verified terminal auto-detection and the Default apps picker")
                    assert send_request(socket_path, {"command": "set_settings", "changes": {
                        "appearance": {"wallpaper": str(image), "wallpaper_mode": "fit"},
                        "panel": {"height": 32}}})["ok"]
                    def desktop_changed():
                        layers = {item["namespace"]: item for item in state()["layer_surfaces"]}
                        return (layers.get("silen-panel", {}).get("exclusive_zone") == 32 and
                                layers.get("silen-wallpaper", {}).get("exclusive_zone") == -1)
                    wait_for(desktop_changed, "live wallpaper and panel updates", compositor)
                    assert str(image) in config.read_text()
                    assert send_request(socket_path, {"command": "set_settings", "changes": {
                        "appearance": {"panel_background": "#131517", "font_size": 13}}})["ok"]
                    assert state()["settings"]["appearance"]["panel_background"] == "#131517"
                    assert send_request(socket_path, {"command": "identify_outputs"})["ok"]
                    wait_for(lambda: any(item["namespace"] == "silen-identify" for item in state()["layer_surfaces"]),
                             "display identification badge", compositor)
                    wait_for(lambda: not any(item["namespace"] == "silen-identify"
                                             for item in state()["layer_surfaces"]),
                             "display identification badge expiry", compositor)
                    assert send_request(socket_path, {"command": "set_settings", "changes": {
                        "panel": {"height": 28}}})["ok"]
                    wait_for(panel_reserved_space, "restored panel height", compositor)
                    assert send_request(socket_path, {"command": "open_switcher"})["ok"]
                    def launcher_placement():
                        for layer in state()["layer_surfaces"]:
                            if layer["namespace"] != "silen-launcher":
                                continue
                            assert layer["exclusive_zone"] == 0
                            assert abs(2 * (layer["x"] - with_panel["x"]) + layer["width"] - with_panel["width"]) <= 2
                            assert layer["y"] >= with_panel["y"]
                            assert layer["y"] <= with_panel["y"] + with_panel["height"] // 3
                            return layer
                        return None

                    wait_for(launcher_placement, "the launcher overlay", compositor)
                    assert state()["outputs"][0] == with_panel
                    assert not state()["windows"]
                    assert send_request(socket_path, {"command": "open_switcher"})["ok"]
                    wait_for(lambda: not any(item["namespace"] == "silen-launcher"
                                             for item in state()["layer_surfaces"]), "the launcher to close", compositor)
                    ctl("launch", "exec silen-settings")
                    settings_window = wait_for(lambda: next((window for window in state()["windows"]
                        if window["app_id"] == "silen-settings"), None), "native Silen Settings window", compositor)
                    ctl("close-window", str(settings_window["id"]))
                    wait_for(lambda: not state()["windows"], "Settings window to close", compositor)

                if args.client:
                    for client in (args.client * 2 if len(args.client) == 1 else args.client):
                        argv = shlex.split(client)
                        if Path(argv[0]).name == "kitty" and "confirm_os_window_close" not in client:
                            # Keep an application-level confirmation prompt from blocking an IPC close test.
                            client += " -o confirm_os_window_close=0"
                        ctl("launch", client)

                    def two_windows():
                        snapshot = state()
                        if len(snapshot["windows"]) != 2:
                            return None
                        if args.shell:
                            dock = next((layer for layer in snapshot["layer_surfaces"]
                                         if layer["namespace"] == "silen-dock"), None)
                            if dock is None or dock["exclusive_zone"] != 52:
                                return None
                            assert dock["exclusive_zone"] == 52 and dock["width"] == 52
                            assert dock["x"] == with_panel["x"]
                            output = snapshot["outputs"][0]
                            assert output["width"] == with_panel["width"] - 52
                            assert output["x"] == with_panel["x"] + 52
                            assert abs(2 * (dock["y"] - output["y"]) + dock["height"] - output["height"]) <= 2
                        return snapshot["windows"]

                    windows = wait_for(two_windows, "two XDG windows", compositor)
                    if args.shell and has_nocturne:
                        previous = next(window["id"] for window in windows if window["focused"])
                        client_sizes = {item["id"]: (item["width"], item["height"]) for item in windows}
                        ctl("open-launcher")
                        launcher = wait_for(lambda: next((window for window in state()["windows"]
                            if window["app_id"] in {"io.instantos.nocturne.launcher", "nocturne-launcher"} and window["focused"]), None),
                            "the Nocturne XDG window", compositor)
                        assert launcher["floating"] and not launcher["manageable"]
                        assert launcher["scene_layer"] == "overlay"
                        assert {item["id"]: (item["width"], item["height"]) for item in state()["windows"]
                                if item["manageable"]} == client_sizes
                        ctl("open-launcher")
                        wait_for(lambda: not any(item["id"] == launcher["id"] for item in state()["windows"]),
                                 "repeated launcher shortcut to close Nocturne", compositor)
                        assert any(item["id"] == previous and item["focused"] for item in state()["windows"])
                        print("Verified GTK3 launcher classification with " + (
                            "the upstream-identity test fixture" if nocturne_fixture else "installed Nocturne"))
                    first, second = sorted(windows, key=lambda window: window["x"])
                    assert second["x"] - (first["x"] + first["width"]) == 6 + 2 * 2
                    assert first["y"] == second["y"]
                    usable = state()["outputs"][0]
                    for window in (first, second):
                        assert window["y"] == usable["y"] + 6 + 2
                        assert window["y"] + window["height"] <= usable["y"] + usable["height"]

                    assert send_request(socket_path, {"command": "set_settings", "changes": {"layout": {"mode": "vertical"}}})["ok"]
                    top, bottom = sorted(state()["windows"], key=lambda window: window["y"])
                    assert bottom["y"] - (top["y"] + top["height"]) == 6 + 2 * 2
                    assert top["x"] == bottom["x"]
                    assert send_request(socket_path, {"command": "set_settings", "changes": {"layout": {"mode": "tiling"}}})["ok"]

                    window_id = str(first["id"])

                    def window():
                        return next(item for item in state()["windows"] if item["id"] == first["id"])

                    ctl("toggle-floating", window_id)
                    assert window()["floating"] and window()["scene_layer"] == "floating"
                    ctl("focus-window", str(second["id"]))
                    assert window()["scene_layer"] == "floating"
                    ctl("toggle-fullscreen", window_id)
                    assert window()["fullscreen"] and window()["scene_layer"] == "fullscreen"
                    ctl("toggle-fullscreen", window_id)
                    assert window()["floating"] and not window()["fullscreen"]
                    assert window()["scene_layer"] == "floating"
                    ctl("toggle-floating", window_id)
                    assert window()["scene_layer"] == "tiled"
                    ctl("move-window-to-workspace", window_id, "1")
                    assert window()["workspace"] == 1
                    ctl("focus-window", window_id)
                    assert window()["focused"]
                    ctl("close-window", window_id)
                    def first_closed():
                        snapshot = state()
                        if any(item["id"] == first["id"] for item in snapshot["windows"]):
                            return None
                        return snapshot
                    wait_for(first_closed, "the XDG client to close", compositor)
                    ctl("focus-workspace", "0")
                    remaining = state()
                    assert remaining["windows"][0]["width"] == remaining["outputs"][0]["width"] - 16
                    if args.shell:
                        ctl("close-window", str(remaining["windows"][0]["id"]))

                        def empty_dock():
                            snapshot = state()
                            if snapshot["windows"] or any(layer["namespace"] == "silen-dock"
                                for layer in snapshot["layer_surfaces"]):
                                return False
                            return snapshot["outputs"][0] == with_panel

                        wait_for(empty_dock, "empty dock to disappear", compositor)

                if gtk_available:
                    fixture = Path(__file__).with_name("transient-fixture.py").resolve()
                    assert send_request(socket_path, {"command": "set_settings", "changes": {"window_rules": {
                        "rules": [{"match": "title", "pattern": "SilenWM floating probe", "placement": "floating"}]
                    }}})["ok"]
                    def fixture_windows():
                        windows = {item["title"]: item for item in state()["windows"]}
                        if all(title in windows for title in ("SilenWM floating probe", "SilenWM transient probe")):
                            return windows["SilenWM floating probe"], windows["SilenWM transient probe"]

                    for backend in ("wayland", "x11") if args.xwayland else ("wayland",):
                        ctl("launch", f"GDK_BACKEND={backend} python3 " + shlex.quote(str(fixture)))
                        parent, child = wait_for(fixture_windows, f"{backend} floating and transient windows", compositor)
                        assert parent["scene_layer"] == "floating" and child["scene_layer"] == "dialog", (parent, child)
                        ctl("toggle-fullscreen", str(parent["id"]))
                        parent, child = fixture_windows()
                        assert parent["scene_layer"] == "fullscreen" and child["scene_layer"] == "fullscreen_dialog"
                        ctl("toggle-fullscreen", str(parent["id"]))
                        ctl("move-window-to-workspace", str(parent["id"]), "1")
                        parent, child = fixture_windows()
                        assert parent["workspace"] == child["workspace"] == 1
                        ctl("close-window", str(child["id"]))
                        wait_for(lambda: not any(item["id"] == child["id"] for item in state()["windows"]),
                                 f"{backend} modal dialog to close", compositor)
                        ctl("close-window", str(parent["id"]))
                        wait_for(lambda: not any(item["id"] in (parent["id"], child["id"]) for item in state()["windows"]),
                                 f"{backend} fixture to close", compositor)
                        print(f"Verified {backend} floating and fullscreen transient stacking")
                    assert send_request(socket_path, {"command": "set_settings", "changes": {
                        "window_rules": {"rules": []}}})["ok"]

                def take_clipboard_capture(mode, name, live_process=compositor):
                    ctl("screenshot", mode)
                    if not shutil.which("wl-paste"):
                        return None
                    paste = runtime / name
                    ctl("launch", "exec wl-paste --no-newline --type image/png > " + shlex.quote(str(paste)))
                    def complete_png():
                        if not paste.exists():
                            return None
                        data = paste.read_bytes()
                        return data if data.endswith(b"IEND\xaeB`\x82") else None
                    return wait_for(complete_png, "PNG clipboard data", live_process)

                ctl("screenshot", "region")
                assert state()["screenshot_selecting"]
                ctl("screenshot", "cancel")
                assert not state()["screenshot_selecting"]
                png = take_clipboard_capture("monitor", "clipboard.png")
                if png:
                    assert png.startswith(b"\x89PNG\r\n\x1a\n")
                    assert struct.unpack_from(">II", png, 16) == (
                        state()["outputs"][0]["pixel_width"], state()["outputs"][0]["pixel_height"])
                    assert not (runtime / "home/Pictures/Screenshots").exists()
                    if args.shell:
                        width, height = struct.unpack_from(">II", png, 16)
                        assert png[37:41] == b"IDAT"
                        length = struct.unpack_from(">I", png, 33)[0]
                        pixels = zlib.decompress(png[41:41 + length])
                        center = (height // 2) * (width * 3 + 1) + 1 + width // 2 * 3
                        assert pixels[center:center + 3] == b"\x10\x40\x70", pixels[center:center + 3]
                trial = {"command": "try_display", "output": state()["outputs"][0]["name"],
                         "scale": 1.25, "x": 20, "y": 30, "transform": 0}
                result = send_request(socket_path, trial)
                assert result["ok"], result
                assert state()["outputs"][0]["position_x"] == 20
                verify_capture()
                if (build / "silenwm-screencopy-test").is_file() or args.capture_probe:
                    print("Verified repeated Wayland screencopy frames at fractional scale")
                fractional = take_clipboard_capture("monitor", "fractional.png")
                if fractional:
                    output = state()["outputs"][0]
                    assert struct.unpack_from(">II", fractional, 16) == (output["pixel_width"], output["pixel_height"])
                assert send_request(socket_path, {"command": "revert_display"})["ok"]
                assert state()["outputs"][0]["position_x"] == 0
                assert send_request(socket_path, trial)["ok"]
                timeout = time.monotonic() + 17
                while state()["display_trial"] and time.monotonic() < timeout:
                    time.sleep(.25)
                assert not state()["display_trial"] and state()["outputs"][0]["position_x"] == 0
                trial["transform"] = 2
                assert send_request(socket_path, trial)["ok"]
                assert send_request(socket_path, {"command": "confirm_display"})["ok"]
                assert "refresh_mhz" in config.read_text()
                ctl("quit")
                assert compositor.wait(timeout=6) == 0
                assert not socket_path.exists()
                if args.shell:
                    second_env = dict(env, WLR_WL_OUTPUTS="2", WLR_HEADLESS_OUTPUTS="2")
                    with subprocess.Popen([executable], env=second_env, stdout=log,
                                          stderr=subprocess.STDOUT, start_new_session=True) as restarted:
                        try:
                            socket_path = wait_for(ready_socket, "restarted session IPC socket", restarted)
                            def restored_wallpaper():
                                snapshot = state()
                                if snapshot["settings"]["appearance"]["wallpaper"] != str(image):
                                    return None
                                layers = [item["output"] for item in snapshot["layer_surfaces"]
                                          if item["namespace"] == "silen-wallpaper"]
                                return snapshot if len(set(layers)) == 2 else None
                            snapshot = wait_for(restored_wallpaper, "persistent wallpaper on two outputs", restarted)
                            assert len(snapshot["outputs"]) == 2
                            restored = next(item for item in snapshot["outputs"] if item["name"] == trial["output"])
                            assert (restored["scale"], restored["position_x"], restored["position_y"], restored["transform"]) == (
                                trial["scale"], trial["x"], trial["y"], trial["transform"])
                            verify_capture()
                            all_outputs = take_clipboard_capture("all", "both-outputs.png", restarted)
                            if all_outputs:
                                combined_width = max(o["position_x"] + o["logical_width"] for o in snapshot["outputs"]) - min(
                                    o["position_x"] for o in snapshot["outputs"])
                                combined_height = max(o["position_y"] + o["logical_height"] for o in snapshot["outputs"]) - min(
                                    o["position_y"] for o in snapshot["outputs"])
                                density = max(1, *(o["scale"] for o in snapshot["outputs"]))
                                assert struct.unpack_from(">II", all_outputs, 16) == (
                                    int(combined_width * density), int(combined_height * density))
                            output = snapshot["outputs"][1]["name"]
                            assert send_request(socket_path, {"command": "set_settings", "changes": {
                                "appearance": {"output_wallpapers": {output: str(image)}}}})["ok"]
                            image.unlink()
                            assert state()["settings"]["appearance"]["wallpaper"] == str(image)
                            ctl("quit")
                            assert restarted.wait(timeout=6) == 0
                        finally:
                            if restarted.poll() is None:
                                restarted.terminate()
                                try:
                                    restarted.wait(timeout=3)
                                except subprocess.TimeoutExpired:
                                    restarted.kill()
                                    restarted.wait()
            except Exception:
                if socket_path and socket_path.exists():
                    try:
                        print("Last live state:", json.dumps(state(), separators=(",", ":")))
                    except (RuntimeError, subprocess.SubprocessError):
                        pass
                log.seek(0)
                print(log.read())
                raise
            finally:
                if compositor.poll() is None:
                    os.killpg(compositor.pid, signal.SIGTERM)
                    try:
                        compositor.wait(timeout=3)
                    except subprocess.TimeoutExpired:
                        os.killpg(compositor.pid, signal.SIGKILL)
                        compositor.wait()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_dir", type=Path)
    parser.add_argument("--backend", choices=("headless", "wayland"), default="headless")
    parser.add_argument("--idle", action="store_true", help="Sample idle CPU and resident memory for five seconds")
    parser.add_argument("--shell", action="store_true", help="Check panel reservation and launcher overlay")
    parser.add_argument("--capture-probe", help="Path to the built Wayland screencopy test client")
    parser.add_argument("--xwayland", action="store_true", help="Enable and check the nested XWayland server")
    parser.add_argument("--client", action="append",
                        help="One XDG application command, repeatable for two different apps")
    args = parser.parse_args()
    if args.client and len(args.client) > 2:
        parser.error("Pass at most two --client arguments")
    smoke(args)
    print("SilenWM session smoke test passed")
