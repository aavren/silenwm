# SilenWM IPC

The compositor listens on `$XDG_RUNTIME_DIR/silenwm-ipc-<PID>.sock` and logs the full path at startup. The runtime directory must belong to the current user and have mode `0700`. The socket uses mode `0600` and the server accepts peers with the same effective user ID.

`silenctl` selects a socket using `--socket PATH`, then `SILENWM_SOCKET`, then discovery when exactly one SilenWM socket exists in the runtime directory. A compositor-launched command inherits `SILENWM_SOCKET` when the listener is available. If an abnormal exit leaves a stale socket, use the path logged by the active session.

## Messages

The Unix stream carries newline-delimited JSON. Keep request lines under 16 KiB, excluding the newline. A new connection receives a state snapshot. State updates can arrive between requests and their replies. Use one outstanding command per connection when matching replies. Slow clients are disconnected if more than 1 MiB of outgoing data would queue for them.

A state snapshot has `type: "state"`, compositor and version strings, a `config_valid` flag, and `outputs`, `windows`, and `workspaces` arrays. Window IDs are scoped to one compositor process. Workspace indices are zero-based and per-output. Window coordinates and the output's usable geometry are expressed in logical pixels.

Each request contains a `command` string. Control commands return `{"ok":true}` or `{"ok":false,"error":"…"}`. The `get_state` command returns a snapshot. `silenctl state` uses the snapshot delivered at connection time.

Use the `windows` array to find a window ID, the `workspaces` array to list workspaces, and the `outputs` array to check each display's active workspace and usable area. The window rectangle describes the surface area inside any reserved tiling border.

| Wire command | Arguments | `silenctl` |
| --- | --- | --- |
| `get_state` | | `state` |
| `focus_window` | Integer `id` | `focus-window ID` |
| `close_window` | Integer `id` | `close-window ID` |
| `toggle_floating` | Integer `id` | `toggle-floating ID` |
| `toggle_fullscreen` | Integer `id` | `toggle-fullscreen ID` |
| `focus_workspace` | Integer `index`, optional output name `output` | `focus-workspace INDEX [OUTPUT]` |
| `move_window_to_workspace` | Integer window `id` and workspace `index` | `move-window-to-workspace ID INDEX` |
| `launch` | Shell command string `exec` | `launch 'COMMAND'` |
| `reload_config` | | `reload-config` |
| `quit` | | `quit` |

An omitted output selects the focused output. `launch` acknowledges that the process was started. It runs the supplied string through `/bin/sh -c`, and the reply does not carry the child's eventual exit status. Give it commands you intend to run. The reload command reports a failed configuration load and retains the previously loaded settings. Output mode and workspace count are applied during output setup and currently require restarting the session.
