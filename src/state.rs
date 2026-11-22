use std::collections::HashMap;
use std::process::Command;
use std::time::Instant;

use smithay::{
    backend::renderer::Color32F,
    input::{SeatState, keyboard::KeyboardHandle, pointer::PointerHandle},
    output::{Mode, Output, PhysicalProperties, Scale, Subpixel},
    reexports::{
        wayland_protocols::xdg::shell::server::xdg_toplevel,
        wayland_server::{DisplayHandle, protocol::wl_surface::WlSurface},
    },
    utils::{Logical, Point, Size, Transform},
    wayland::{
        compositor::{CompositorState, with_states},
        output::OutputManagerState,
        selection::data_device::DataDeviceState,
        shell::xdg::{ToplevelSurface, XdgShellState, XdgToplevelSurfaceData},
        shm::ShmState,
    },
};

use crate::{
    config::{Config, parse_color},
    window::{
        layout::{Rect, master_stack},
        manager::WindowManager,
        window::{Window, WindowId, WindowMode},
    },
};

pub struct State {
    pub config: Config,
    pub compositor_state: CompositorState,
    pub xdg_shell_state: XdgShellState,
    pub shm_state: ShmState,
    pub seat_state: SeatState<State>,
    pub data_device_state: DataDeviceState,
    #[allow(dead_code)]
    pub output_manager_state: OutputManagerState,
    pub output: Output,
    pub keyboard: KeyboardHandle<State>,
    pub pointer: PointerHandle<State>,
    pub window_manager: WindowManager,
    pub surfaces: HashMap<WindowId, ToplevelSurface>,
    pub window_rects: HashMap<WindowId, Rect>,
    pub next_window_id: u64,
    pub output_size: Size<i32, Logical>,
    pub pointer_location: Point<f64, Logical>,
    pub start_time: Instant,
    pub needs_redraw: bool,
    pub running: bool,
    pub socket_name: String,
    pub background_color: Color32F,
    pub focused_border_color: Color32F,
    pub unfocused_border_color: Color32F,
}

impl State {
    pub fn new(
        config: Config,
        display_handle: &DisplayHandle,
        output_size: Size<i32, Logical>,
        socket_name: String,
    ) -> Result<Self, Box<dyn std::error::Error>> {
        let compositor_state = CompositorState::new::<State>(display_handle);
        let xdg_shell_state = XdgShellState::new::<State>(display_handle);
        let shm_state = ShmState::new::<State>(display_handle, vec![]);
        let data_device_state = DataDeviceState::new::<State>(display_handle);
        let output_manager_state = OutputManagerState::new_with_xdg_output::<State>(display_handle);

        let output = Output::new(
            "silenwm-winit".into(),
            PhysicalProperties {
                size: (520, 300).into(),
                subpixel: Subpixel::Unknown,
                make: "SilenWM".into(),
                model: "Nested".into(),
            },
        );
        let mode = Mode {
            size: (output_size.w.max(1), output_size.h.max(1)).into(),
            refresh: 60_000,
        };
        output.change_current_state(
            Some(mode),
            Some(Transform::Normal),
            Some(Scale::Integer(1)),
            Some((0, 0).into()),
        );
        output.set_preferred(mode);
        output.create_global::<State>(display_handle);

        let mut seat_state = SeatState::new();
        let mut seat = seat_state.new_wl_seat(display_handle, "silenwm");
        let keyboard = seat.add_keyboard(Default::default(), 200, 25)?;
        let pointer = seat.add_pointer();

        let background_color = parse_color(&config.appearance.background)
            .map(color)
            .unwrap_or_else(|| Color32F::new(0.075, 0.08, 0.065, 1.0));
        let focused_border_color = parse_color(&config.appearance.focused_border)
            .map(color)
            .unwrap_or_else(|| Color32F::new(0.64, 0.65, 0.54, 1.0));
        let unfocused_border_color = parse_color(&config.appearance.unfocused_border)
            .map(color)
            .unwrap_or_else(|| Color32F::new(0.27, 0.28, 0.24, 1.0));

        Ok(Self {
            config,
            compositor_state,
            xdg_shell_state,
            shm_state,
            seat_state,
            data_device_state,
            output_manager_state,
            output,
            keyboard,
            pointer,
            window_manager: WindowManager::new(),
            surfaces: HashMap::new(),
            window_rects: HashMap::new(),
            next_window_id: 1,
            output_size,
            pointer_location: (0.0, 0.0).into(),
            start_time: Instant::now(),
            needs_redraw: true,
            running: true,
            socket_name,
            background_color,
            focused_border_color,
            unfocused_border_color,
        })
    }

    pub fn add_toplevel(&mut self, surface: ToplevelSurface) {
        let id = WindowId(self.next_window_id);
        self.next_window_id += 1;

        let title = surface_title(&surface).unwrap_or_else(|| format!("Window {}", id.0));
        self.window_manager.add_window(Window {
            id,
            title,
            mode: WindowMode::Tiled,
        });
        self.surfaces.insert(id, surface);

        self.relayout();
        self.focus_window(id);
        self.needs_redraw = true;
    }

    pub fn remove_toplevel(&mut self, surface: &ToplevelSurface) {
        let id = self
            .surfaces
            .iter()
            .find(|(_, known)| known.wl_surface() == surface.wl_surface())
            .map(|(id, _)| *id);

        let Some(id) = id else {
            return;
        };

        self.surfaces.remove(&id);
        self.window_rects.remove(&id);
        self.window_manager.remove_window(id);
        self.relayout();

        if let Some(focused) = self.window_manager.focused {
            self.focus_window(focused);
        } else {
            let keyboard = self.keyboard.clone();
            keyboard.set_focus(self, None, 0.into());
        }

        self.needs_redraw = true;
    }

    pub fn update_title(&mut self, surface: &ToplevelSurface) {
        let Some(title) = surface_title(surface) else {
            return;
        };

        let id = self
            .surfaces
            .iter()
            .find(|(_, known)| known.wl_surface() == surface.wl_surface())
            .map(|(id, _)| *id);

        if let Some(window) = id.and_then(|id| {
            self.window_manager
                .windows
                .iter_mut()
                .find(|window| window.id == id)
        }) {
            window.title = title;
        }
    }

    pub fn focus_window(&mut self, id: WindowId) {
        self.window_manager.focused = Some(id);

        for (window_id, surface) in &self.surfaces {
            let activated = *window_id == id;
            surface.with_pending_state(|state| {
                if activated {
                    state.states.set(xdg_toplevel::State::Activated);
                } else {
                    state.states.unset(xdg_toplevel::State::Activated);
                }
            });
            surface.send_configure();
        }

        let focused_surface = self
            .surfaces
            .get(&id)
            .map(|surface| surface.wl_surface().clone());
        let keyboard = self.keyboard.clone();
        keyboard.set_focus(self, focused_surface, 0.into());
        self.needs_redraw = true;
    }

    pub fn close_focused(&mut self) {
        if let Some(id) = self.window_manager.focused {
            if let Some(surface) = self.surfaces.get(&id) {
                surface.send_close();
            }
        }
    }

    pub fn window_at(&self, point: Point<f64, Logical>) -> Option<(WindowId, Point<f64, Logical>)> {
        for window in self.window_manager.windows.iter().rev() {
            let Some(rect) = self.window_rects.get(&window.id) else {
                continue;
            };

            let left = rect.x as f64;
            let top = rect.y as f64;
            let right = left + rect.width as f64;
            let bottom = top + rect.height as f64;

            if point.x >= left && point.x < right && point.y >= top && point.y < bottom {
                let border = self.config.appearance.border_width as f64;
                return Some((
                    window.id,
                    Point::from((point.x - left - border, point.y - top - border)),
                ));
            }
        }

        None
    }

    pub fn surface_for(&self, id: WindowId) -> Option<&WlSurface> {
        self.surfaces.get(&id).map(ToplevelSurface::wl_surface)
    }

    pub fn relayout(&mut self) {
        let tiled = self
            .window_manager
            .tiled_windows()
            .into_iter()
            .map(|window| window.id)
            .collect::<Vec<_>>();

        let area = Rect {
            x: 0,
            y: 0,
            width: self.output_size.w.max(1) as u32,
            height: self.output_size.h.max(1) as u32,
        };
        let rects = master_stack(
            area,
            tiled.len(),
            self.config.layout.master_ratio,
            self.config.layout.outer_gap,
            self.config.layout.inner_gap,
        );

        self.window_rects.clear();
        for (id, rect) in tiled.into_iter().zip(rects) {
            self.window_rects.insert(id, rect);

            let Some(surface) = self.surfaces.get(&id) else {
                continue;
            };
            let border = self
                .config
                .appearance
                .border_width
                .min(rect.width / 2)
                .min(rect.height / 2);
            let width = rect.width.saturating_sub(border * 2).max(1) as i32;
            let height = rect.height.saturating_sub(border * 2).max(1) as i32;

            surface.with_pending_state(|state| {
                state.size = Some((width, height).into());
                state.bounds = Some((width, height).into());
            });
            surface.send_configure();
        }

        self.needs_redraw = true;
    }

    pub fn update_output_size(&mut self, size: Size<i32, Logical>) {
        if size.w <= 0 || size.h <= 0 || size == self.output_size {
            return;
        }

        self.output_size = size;
        let mode = Mode {
            size: (size.w, size.h).into(),
            refresh: 60_000,
        };
        self.output
            .change_current_state(Some(mode), None, None, None);
        self.output.set_preferred(mode);
        self.relayout();
    }

    pub fn spawn_terminal(&mut self) {
        let command = self.config.keybindings.terminal_command.trim();
        if command.is_empty() {
            eprintln!("silenwm: terminal_command is empty");
            return;
        }

        match Command::new("sh")
            .arg("-c")
            .arg(command)
            .env("WAYLAND_DISPLAY", &self.socket_name)
            .spawn()
        {
            Ok(_) => {}
            Err(error) => eprintln!("silenwm: failed to launch terminal: {error}"),
        }
    }
}

fn surface_title(surface: &ToplevelSurface) -> Option<String> {
    with_states(surface.wl_surface(), |states| {
        states
            .data_map
            .get::<XdgToplevelSurfaceData>()
            .and_then(|data| data.lock().ok())
            .and_then(|data| data.title.clone())
    })
}

fn color(rgb: [f32; 3]) -> Color32F {
    Color32F::new(rgb[0], rgb[1], rgb[2], 1.0)
}
