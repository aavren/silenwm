# SilenWM v1.0 hardware checklist

Record the outcome and date for each step. Include the reviewed report from **Silen Settings → About → Copy System Information**, GPU driver version, monitor scale and refresh rate, and the affected application version and package type.

## Install and start

1. From your normal user account, run `just check` and `SILENWM_DRY_RUN=1 just install`. Review the proposed packages. Run `just install` and confirm the installation reports SilenWM 1.0.0.
2. Log out of the existing desktop. Select **SilenWM** in your display manager and sign in. Check that the panel is present, the dock is empty and hidden, and the first running application populates the dock.
3. Run `silenwm --version`, `silenctl --version` and `silenctl state` in a SilenWM terminal. Verify the backend is DRM and the renderer is the expected accelerated renderer. Check that `printf '%s\n' "$XDG_CURRENT_DESKTOP" "$WAYLAND_DISPLAY"` reports SilenWM and its active socket.

## Settings and desktop shell

1. Open Settings with **Super+I**. Change inner and outer gaps, border thickness and focused/unfocused colors while two windows tile. Change panel height and font size, dock size and color, and a theme preset. Confirm the visible surfaces update immediately. Compare with `silenctl settings`.
2. Apply a wallpaper from `~/Pictures/Wallpapers/`. Switch images, change fitting modes and remove the selected source to check the solid fallback. Re-add the image. Log out, log back in, and verify Settings and the desktop restore the chosen values.
3. Preview a safe scale or refresh change in Displays. Let it time out, then repeat and confirm. Verify the session restores the previous mode after the timeout and remembers the confirmed mode after login. Repeat with a second display and disconnect it during a trial.
4. Record a shortcut and attempt to assign a conflicting combination. Check that the accepted shortcut works and the rejected value is restored. Review the report copied from About in a text editor.

## Audio and floating windows

1. Run `pactl get-default-sink`, `pactl get-sink-mute @DEFAULT_SINK@` and `pactl get-sink-volume @DEFAULT_SINK@`. Change volume using shortcuts, the panel, Settings and an external audio tool. Check muted, unmuted at zero, low, medium and high. Mute the microphone independently and verify the speaker icon stays accurate.
2. Switch between speakers and a USB or Bluetooth headset. Disconnect the current default device. Check that audio remains controllable in Settings and the panel follows the active output.
3. Open tiled windows and a window with a floating rule. Focus a tiled window underneath, then open a second floater. Click each floater to raise it. Open a file chooser from a tiled, floating and fullscreen parent. Switch workspaces, toggle fullscreen and close the dialog. Repeat with an XWayland application and compare focus and stacking.

## Recording and sharing

1. From inside SilenWM run:
   
   ```sh
   wayland-info | rg 'screencopy|image_copy_capture|image_capture_source|linux_dmabuf|presentation'
   gdbus call --session --dest org.freedesktop.portal.Desktop \
     --object-path /org/freedesktop/portal/desktop \
     --method org.freedesktop.DBus.Properties.Get \
     org.freedesktop.portal.ScreenCast AvailableSourceTypes
   wpctl status
   ```

2. Open OBS and add **Screen Capture (PipeWire)**. Select a monitor in the chooser, record at least 10 seconds, and open the recording to verify moving frames, cursor behavior and the chosen output. Repeat on a second monitor at a different scale or rotation. Repeat with Flatpak OBS when available.
3. Share a monitor in Firefox and Chromium, and in a Discord client that exposes PipeWire sharing, and verify that another participant or a test receiver sees moving frames. Stop each share and confirm the stream closes.
4. For diagnosis on systemd systems, read `journalctl --user -b -u xdg-desktop-portal -u xdg-desktop-portal-wlr -u pipewire -u wireplumber`. On other systems, inspect the corresponding service logs. Confirm the portal reports the wlr backend and review any startup and frame-delivery errors.

## Application responsiveness and logout

1. Compare typing, scrolling, video playback and resize responsiveness in a Qt app, GTK app, Kitty, Firefox, Chromium or Electron, an XWayland app and a GPU-accelerated app. Test one and multiple windows, fullscreen, and a high-refresh mode where available. Record exactly which combination lags and compare against a known-good session on the same display and driver.
2. Start Nocturne with **Super+Space**, launch an application and check that it opens in SilenWM. Open the launcher repeatedly and cancel with Escape to verify restored focus.
3. Press **Super+Shift+S**, drag and paste into an image-capable application. Repeat across outputs and test Escape during selection. Confirm default capture leaves no file.
4. Log out from the panel. Check that the display manager returns and the SilenWM compositor and panel exit. Log in again to check for duplicate shell processes.
