# Troubleshooting SilenWM

## Collect useful state

Use **Silen Settings → About → Copy System Information** for a reviewed diagnostic report. Use `silenctl state` locally for outputs and windows and `silenctl settings` for current preferences. The raw IPC payload can contain window titles, paths and custom commands. Remove those details before sharing it.

## Settings appear unchanged

Open Settings from the active SilenWM session with **Super+I**. Check any error at the bottom of the window. Verify that the user owns the configuration directory and can write it. Correct malformed TOML before retrying. `silenctl reload-config` reports a failed reload while retaining the last working configuration. Startup preferences apply at the next login and window rules apply when windows open.

## OBS has no PipeWire capture source

Check `just check` and follow the capture section of the [hardware checklist](hardware-checklist.md). SilenWM routes ScreenCast and Screenshot to the wlr backend through `silenwm-portals.conf`, with GTK for general desktop portals. Check user portal preferences for overrides. If switching between desktops on the same user bus, sign out of all graphical sessions before selecting SilenWM so the portal starts on the new Wayland socket. Keep the standard chooser enabled for interactive sharing. The integrated region screenshot shortcut uses a separate capture path and clipboard.

## Incorrect audio state or no devices

Check the active default output and compare the panel against `pactl get-sink-mute @DEFAULT_SINK@` and `pactl get-sink-volume @DEFAULT_SINK@`. Check the PulseAudio-compatible server and PipeWire session manager where applicable. A speaker with an exclamation mark means the default output state is unavailable. A speaker with a cross indicates output mute.

## Slow applications or black frames

Record the active renderer, backend, refresh rate and affected application's display technology. Compare native Wayland with XWayland on the same GPU. For a nested debug session run `just debug` from a Wayland terminal. For a DRM session run `SILENWM_DEBUG=1 silen-session` from a suitable logged-out virtual terminal. Use the [hardware checklist](hardware-checklist.md) to collect reproducible results.
