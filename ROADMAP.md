# SilenWM roadmap

| Phase | Status | Milestone |
| --- | --- | --- |
| Foundation | Completed | Recover the C++ takeover tree and identify the active wlroots target, preserved Rust prototype, and unfinished components. |
| Foundation | Completed | Build, stage, and uninstall the independent IPC client. Document the IPC contract. |
| Foundation | Completed | Move the C++ project to the root, archive the Rust prototype locally, and verify a fresh wlroots 0.20.2 build, CTest, and staged installation. |
| Foundation | In progress | Verify post-migration headless and nested startup with real clients and clean shutdown in a socket-enabled session. |
| Window management | Completed | Test layout geometry and directional neighbor scoring independently of the compositor. |
| Window management | In progress | Run the session smoke test with real clients. Check both split directions, retiling on close, workspaces, floating and fullscreen transitions, live IPC, and clean exit. Verify rendering, keyboard, mouse, and dialog behavior interactively. |
| Window management | Planned | Validate XWayland and multi-output workflows and complete runtime output management. |
| Desktop shell | Planned | Land a layer-shell panel with exclusive space, workspace indicators, active and pinned apps, and a desktop-entry launcher with keyboard navigation. |
| Configuration | Planned | Deliver native Qt 6 settings backed by real configuration and live compositor actions. Introduce shared Event Horizon theming and add monitor, keyboard, wallpaper, and panel controls as their backends mature. |
| Desktop services | Planned | Integrate tray, notifications, quick settings, audio, network, session controls, lock, clipboard, and screenshots. Validate PipeWire and XDG Desktop Portal screen sharing. |
| Distribution | Planned | Validate Fedora and Arch builds, DRM on Intel, AMD and NVIDIA, display-manager startup, packaging, and session performance. |
