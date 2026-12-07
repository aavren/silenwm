#!/usr/bin/env python3
"""Exercise the built compositor through silenctl in an isolated runtime directory."""

import argparse
import json
import os
from pathlib import Path
import signal
import socket
import subprocess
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


def smoke(args):
    build = args.build_dir.resolve()
    env = dict(os.environ, WLR_BACKENDS=args.backend, WLR_RENDERER="pixman",
               SILENWM_DISABLE_XWAYLAND="1")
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
        pristine = "[layout]\ninner_gap = 11\n"
        config.write_text(pristine)
        env.update(XDG_RUNTIME_DIR=directory, SILENWM_CONFIG=str(config))
        with (runtime / "compositor.log").open("w+") as log:
            compositor = subprocess.Popen([build / "silenwm"], env=env, stdout=log,
                                          stderr=subprocess.STDOUT, start_new_session=True)
            socket_path = runtime / f"silenwm-ipc-{compositor.pid}.sock"

            def ctl(*command, expected=0):
                result = subprocess.run([build / "silenctl", "--socket", str(socket_path), *command],
                                        env=env, capture_output=True, text=True, timeout=6)
                if result.returncode != expected:
                    raise RuntimeError(f"silenctl {' '.join(command)}: {result.stderr.strip()}")
                return json.loads(result.stdout) if expected == 0 else None

            def state():
                return ctl("state")

            try:
                wait_for(socket_path.is_socket, "IPC socket", compositor)
                assert len(state()["outputs"]) == 1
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

                if args.client:
                    for client in (args.client * 2 if len(args.client) == 1 else args.client):
                        ctl("launch", client)

                    def two_windows():
                        windows = state()["windows"]
                        return windows if len(windows) == 2 else None

                    windows = wait_for(two_windows, "two XDG windows", compositor)
                    first, second = sorted(windows, key=lambda window: window["x"])
                    assert second["x"] - (first["x"] + first["width"]) == 15
                    assert first["y"] == second["y"]

                    config.write_text(pristine + 'mode = "vertical"\n')
                    ctl("reload-config")
                    top, bottom = sorted(state()["windows"], key=lambda window: window["y"])
                    assert bottom["y"] - (top["y"] + top["height"]) == 15
                    assert top["x"] == bottom["x"]
                    config.write_text(pristine)
                    ctl("reload-config")

                    window_id = str(first["id"])

                    def window():
                        return next(item for item in state()["windows"] if item["id"] == first["id"])

                    ctl("toggle-floating", window_id)
                    assert window()["floating"]
                    ctl("toggle-fullscreen", window_id)
                    assert window()["fullscreen"]
                    ctl("toggle-fullscreen", window_id)
                    assert window()["floating"] and not window()["fullscreen"]
                    ctl("toggle-floating", window_id)
                    ctl("move-window-to-workspace", window_id, "1")
                    assert window()["workspace"] == 1
                    ctl("focus-window", window_id)
                    assert window()["focused"]
                    ctl("close-window", window_id)
                    wait_for(lambda: len(state()["windows"]) == 1,
                             "the XDG client to close", compositor)
                    ctl("focus-workspace", "0")
                    remaining = state()
                    assert remaining["windows"][0]["width"] == remaining["outputs"][0]["width"] - 20

                ctl("quit")
                assert compositor.wait(timeout=6) == 0
                assert not socket_path.exists()
            except Exception:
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
    parser.add_argument("--client", action="append",
                        help="One XDG application command, repeatable for two different apps")
    args = parser.parse_args()
    if args.client and len(args.client) > 2:
        parser.error("Pass at most two --client arguments")
    smoke(args)
    print("SilenWM session smoke test passed")
