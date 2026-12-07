#!/usr/bin/env python3
import argparse
import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import tempfile
import time

import gi
gi.require_version("Gst", "1.0")
from gi.repository import Gio, GLib, Gst

parser = argparse.ArgumentParser(description="Exercise the real XDG capture portal on a private bus and PipeWire graph")
parser.add_argument("build_dir", type=Path)
parser.add_argument("--runtime-prefix", type=Path, default=Path("/usr"),
                    help="Prefix supplying dbus-daemon, xdg-desktop-portal-wlr and optional GStreamer libraries")
parser.add_argument("--nested", action="store_true", help="Use a nested Wayland output instead of headless")
args = parser.parse_args()
repo = Path(__file__).resolve().parents[1]
build = args.build_dir.resolve()
rpms = args.runtime_prefix.resolve()
nested = args.nested
if nested and not os.environ.get("WAYLAND_DISPLAY"):
    parser.error("--nested requires a Wayland terminal")
if build.name == "bin":
    portal_config = build.parent / "share/xdg-desktop-portal/silenwm-portals.conf"
else:
    portal_config = repo / "config/silenwm-portals.conf"
original = dict(os.environ)
run = Path(tempfile.mkdtemp(prefix="silen-portal-test-"))
env = dict(original, HOME=str(run / "home"), XDG_RUNTIME_DIR=str(run),
    XDG_CONFIG_HOME=str(run / "config"), XDG_DATA_HOME=str(run / "data"), XDG_CACHE_HOME=str(run / "cache"),
    XDG_DATA_DIRS=f"{run}/data:/usr/share", XDG_CURRENT_DESKTOP="SilenWM", XDG_SESSION_DESKTOP="SilenWM",
    XDG_SESSION_TYPE="wayland", SILENWM_DISABLE_XWAYLAND="1", SILENWM_NESTED="1",
    WLR_BACKENDS="wayland" if nested else "headless", WLR_RENDERER="pixman",
    WLR_HEADLESS_OUTPUTS="1", WLR_WL_OUTPUTS="1",
    PIPEWIRE_RUNTIME_DIR=str(run), PIPEWIRE_REMOTE="pipewire-0",
    GST_PLUGIN_PATH=str(rpms / "lib64/gstreamer-1.0"), GST_REGISTRY=str(run / "gst.bin"),
    DBUS_SESSION_BUS_ADDRESS=f"unix:path={run}/bus", DBUS_SYSTEM_BUS_ADDRESS=f"unix:path={run}/no-system-bus", SILENWM_CONFIG=str(run / "silenwm.toml"))
for name in ("WAYLAND_SOCKET", "DISPLAY", "SILENWM_SOCKET", "SILENWM_MANAGED_SESSION"):
    env.pop(name, None)
if nested:
    env["WAYLAND_DISPLAY"] = str(Path(original["XDG_RUNTIME_DIR"]) / original["WAYLAND_DISPLAY"])
else:
    env.pop("WAYLAND_DISPLAY", None)
for name in ("HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME"):
    Path(env[name]).mkdir()
(run / "silenwm.toml").write_text('[startup]\napplications=[]\n[appearance]\nbackground="#224466"\n')
bus_services = run / "data/dbus-1/services"
bus_services.mkdir(parents=True)
portal_data = run / "data/xdg-desktop-portal"
(portal_data / "portals").mkdir(parents=True)
shutil.copyfile(portal_config, portal_data / "silenwm-portals.conf")
shutil.copyfile(rpms / "share/xdg-desktop-portal/portals/wlr.portal", portal_data / "portals/wlr.portal")
for name, path in {
    "org.freedesktop.portal.Desktop": "/usr/libexec/xdg-desktop-portal -v",
    "org.freedesktop.impl.portal.PermissionStore": "/usr/libexec/xdg-permission-store",
    "org.freedesktop.impl.portal.desktop.wlr": f"{rpms}/libexec/xdg-desktop-portal-wlr -l DEBUG",
}.items():
    (bus_services / f"{name}.service").write_text(f"[D-BUS Service]\nName={name}\nExec={path}\n")
# This configuration exists only on the isolated test bus. It selects the sole synthetic output.
chooser = run / "config/xdg-desktop-portal-wlr"
chooser.mkdir()
(chooser / "config").write_text("[screencast]\nchooser_type=none\nforce_mod_linear=1\n")
procs = []
clean = False
def spawn(name, *args, extra=None):
    f = (run / (name + ".log")).open("w")
    proc = subprocess.Popen(args, env=dict(env, **(extra or {})), stdout=f,
                            stderr=subprocess.STDOUT, start_new_session=True)
    procs.append((name, proc))
    f.close()
    return proc

def wait_path(path):
    for _ in range(100):
        if path.exists(): return
        time.sleep(.05)
    raise RuntimeError(f"No {path}")

try:
    private_bus = run / "dbus.conf"
    private_bus.write_text(f"""<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN" "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig><type>session</type><listen>unix:path={run}/bus</listen><auth>EXTERNAL</auth>
<servicedir>{bus_services}</servicedir>
<servicedir>/usr/share/dbus-1/services</servicedir>
<policy context="default"><allow send_destination="*"/><allow receive_sender="*"/><allow own="*"/></policy>
</busconfig>""")
    local_libs = {"LD_LIBRARY_PATH": str(rpms / "lib64")}
    spawn("dbus", rpms / "bin/dbus-daemon", f"--config-file={private_bus}", "--nofork", extra=local_libs)
    wait_path(run / "bus")
    spawn("pipewire", "pipewire")
    wait_path(run / "pipewire-0")
    spawn("wireplumber", "wireplumber", "--profile=policy")
    compositor = spawn("silenwm", build / "silenwm")
    ipc = None
    for _ in range(100):
        ipc = next(run.glob("silenwm-ipc-*.sock"), None)
        if ipc: break
        if compositor.poll() is not None: raise RuntimeError("Compositor exited")
        time.sleep(.05)
    assert ipc
    state = json.loads(subprocess.check_output([build / "silenctl", "--socket", ipc, "state"], env=env))
    expected = state["outputs"][0]
    env.update(WAYLAND_DISPLAY=state["wayland_socket"], SILENWM_SOCKET=str(ipc))
    subprocess.run([build / "silen-autostart", "--environment"], check=True,
        env=dict(env, SILENWM_PRIVATE_BUS="1"))
    os.environ.update(env)
    Gst.init(None)
    bus = Gio.bus_get_sync(Gio.BusType.SESSION)
    desktop = "org.freedesktop.portal.Desktop"
    path = "/org/freedesktop/portal/desktop"
    api = "org.freedesktop.portal.ScreenCast"
    types = bus.call_sync(desktop, path, "org.freedesktop.DBus.Properties", "Get",
        GLib.Variant("(ss)", (api, "AvailableSourceTypes")), None, Gio.DBusCallFlags.NONE, 15000, None).unpack()[0]
    assert types & 1, types
    print(f"Portal advertised capture types {types}", flush=True)

    def call(method, signature, args, token):
        ready = {}
        request = f"{path}/request/{bus.get_unique_name()[1:].replace('.', '_')}/{token}"
        def response(_connection, _sender, _path, _interface, _member, parameters):
            result, config = parameters.unpack()
            ready.update(result=result, config=config)
        sub = bus.signal_subscribe(None, "org.freedesktop.portal.Request", "Response",
            request, None, Gio.DBusSignalFlags.NONE, response)
        try:
            assert bus.call_sync(desktop, path, api, method, GLib.Variant(signature, args),
                None, Gio.DBusCallFlags.NONE, 15000, None).unpack()[0] == request
            deadline = time.monotonic() + 15
            while not ready and time.monotonic() < deadline:
                GLib.MainContext.default().iteration(False)
                time.sleep(.01)
            assert ready.get("result") == 0, (method, ready)
            return ready["config"]
        finally:
            bus.signal_unsubscribe(sub)

    session = call("CreateSession", "(a{sv})", ({"handle_token": GLib.Variant("s", "create"),
        "session_handle_token": GLib.Variant("s", "stream")},), "create")["session_handle"]
    call("SelectSources", "(oa{sv})", (session, {"handle_token": GLib.Variant("s", "select"),
        "types": GLib.Variant("u", 1), "multiple": GLib.Variant("b", False),
        "cursor_mode": GLib.Variant("u", 2)}), "select")
    streams = call("Start", "(osa{sv})", (session, "", {"handle_token": GLib.Variant("s", "start")}), "start")["streams"]
    assert len(streams) == 1, streams
    node, _ = streams[0]
    reply, fds = bus.call_with_unix_fd_list_sync(desktop, path, api, "OpenPipeWireRemote",
        GLib.Variant("(oa{sv})", (session, {})), None, Gio.DBusCallFlags.NONE, 5000, None, None)
    fd = fds.get(reply.unpack()[0])
    time.sleep(.25)
    pipeline = Gst.parse_launch(f"pipewiresrc fd={fd} path={node} min-buffers=8 ! video/x-raw ! videoconvert ! "
        "video/x-raw,format=RGB ! appsink name=frames sync=false async=false enable-last-sample=false max-buffers=1 drop=true")
    pipeline.set_state(Gst.State.PLAYING)
    frames = pipeline.get_by_name("frames")
    try:
        for index, color in enumerate(("#224466", "#705030", "#216D42")):
            if index:
                subprocess.run([build / "silenctl", "--socket", ipc, "set-settings",
                    json.dumps({"appearance": {"background": color}})], env=env, check=True,
                    stdout=subprocess.DEVNULL, timeout=5)
            rgb = sorted(bytes.fromhex(color[1:]))
            deadline = time.monotonic() + 6
            while time.monotonic() < deadline:
                sample = frames.emit("try-pull-sample", Gst.SECOND)
                if sample is None:
                    issue = pipeline.get_bus().pop_filtered(Gst.MessageType.ERROR)
                    if issue:
                        raise RuntimeError(issue.parse_error())
                    continue
                structure = sample.get_caps().get_structure(0)
                dimensions = (structure.get_value("width"), structure.get_value("height"))
                assert dimensions == (expected["pixel_width"], expected["pixel_height"]), dimensions
                buffer = sample.get_buffer()
                byte_count = buffer.get_size()
                # Accept either RGB or BGR channel order and an unused or alpha byte.
                pixels = bytes(buffer.extract_dup(0, min(byte_count, 8192)))
                del buffer, sample
                if any(sorted(pixels[i:i+3]) == rgb for i in range(len(pixels) - 2)):
                    print(f"PipeWire frame {index + 1} {dimensions[0]}×{dimensions[1]} {byte_count} bytes", flush=True)
                    break
            else:
                raise RuntimeError(f"No PipeWire frame matched background {color}")
    finally:
        pipeline.set_state(Gst.State.NULL)
    bus.call_sync(desktop, session, "org.freedesktop.portal.Session", "Close", None, None, Gio.DBusCallFlags.NONE, 5000, None)
    print("Portal session closed cleanly", flush=True)
except Exception:
    for log in sorted(run.glob("*.log")):
        print(f"--- {log.name}\n{log.read_text()[-3500:]}", file=sys.stderr)
    print(f"Logs stored in {run}", file=sys.stderr)
    raise
else:
    clean = True
finally:
    for name, process in reversed(procs):
        if process.poll() is None:
            os.killpg(process.pid, signal.SIGTERM)
    for name, process in procs:
        try: process.wait(3)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait(3)
    if clean:
        shutil.rmtree(run)
