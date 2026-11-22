use std::{os::fd::AsFd, sync::Arc};

use smithay::{
    backend::{
        input::{
            AbsolutePositionEvent, Axis, AxisRelativeDirection, Event, InputEvent,
            PointerAxisEvent, PointerButtonEvent,
        },
        renderer::{
            Frame, Renderer,
            element::{
                Id, Kind,
                solid::SolidColorRenderElement,
                surface::{WaylandSurfaceRenderElement, render_elements_from_surface_tree},
            },
            gles::GlesRenderer,
            utils::{CommitCounter, draw_render_elements},
        },
        winit::{self, WinitEvent, WinitGraphicsBackend},
    },
    input::pointer::{AxisFrame, ButtonEvent, MotionEvent},
    reexports::{
        calloop::{EventLoop, Interest, Mode, PostAction, generic::Generic},
        wayland_server::{Client, Display, ListeningSocket, protocol::wl_surface::WlSurface},
    },
    utils::{Logical, Point, Rectangle, Size, Transform},
    wayland::compositor::{SurfaceAttributes, TraversalAction, with_surface_tree_downward},
};

use crate::{state::State, wayland::handlers::ClientState};

struct LoopData {
    display: Display<State>,
    state: State,
    backend: WinitGraphicsBackend<GlesRenderer>,
    listener: ListeningSocket,
    clients: Vec<Client>,
}

pub fn run() -> Result<(), Box<dyn std::error::Error>> {
    let config = crate::config::load()?;
    println!("Starting {}", config.general.name);

    let (backend, winit_event_loop) = winit::init::<GlesRenderer>()?;
    backend.window().set_title(&config.general.name);

    let size = backend.window_size();
    let output_size: Size<i32, Logical> = (size.w, size.h).into();

    let display: Display<State> = Display::new()?;
    let listener = ListeningSocket::bind_auto("silenwm", 0..=32)?;
    let socket_name = listener
        .socket_name()
        .unwrap_or_default()
        .to_string_lossy()
        .into_owned();

    let state = State::new(config, &display.handle(), output_size, socket_name.clone())?;
    println!("Listening on WAYLAND_DISPLAY={socket_name}");

    let mut data = LoopData {
        display,
        state,
        backend,
        listener,
        clients: Vec::new(),
    };

    render(&mut data.backend, &mut data.state)?;
    data.state.needs_redraw = false;

    let mut event_loop = EventLoop::try_new()?;
    let handle = event_loop.handle();

    handle.insert_source(winit_event_loop, |event, _, data: &mut LoopData| {
        data.handle_winit_event(event);
    })?;

    let listener_fd = data.listener.as_fd().try_clone_to_owned()?;
    handle.insert_source(
        Generic::new(listener_fd, Interest::READ, Mode::Level),
        |_, _, data| {
            data.accept_clients()?;
            Ok(PostAction::Continue)
        },
    )?;

    let display_fd = data.display.as_fd().try_clone_to_owned()?;
    handle.insert_source(
        Generic::new(display_fd, Interest::READ, Mode::Level),
        |_, _, data| {
            data.dispatch_wayland()?;
            Ok(PostAction::Continue)
        },
    )?;

    while data.state.running {
        event_loop.dispatch(None, &mut data)?;

        if !data.state.running {
            break;
        }

        data.display.flush_clients()?;

        if data.state.needs_redraw {
            render(&mut data.backend, &mut data.state)?;
            data.state.needs_redraw = false;
        }
    }

    println!("SilenWM compositor stopped.");
    Ok(())
}

impl LoopData {
    fn handle_winit_event(&mut self, event: WinitEvent) {
        match event {
            WinitEvent::CloseRequested => self.state.running = false,
            WinitEvent::Resized { size, .. } => {
                self.state.update_output_size((size.w, size.h).into());
                self.state.needs_redraw = true;
            }
            WinitEvent::Redraw => self.state.needs_redraw = true,
            WinitEvent::Focus(_) => {}
            WinitEvent::Input(event) => self.handle_input(event),
        }
    }

    fn handle_input(&mut self, event: InputEvent<smithay::backend::winit::WinitInput>) {
        match event {
            InputEvent::Keyboard { event } => {
                crate::input::keyboard::handle_keyboard_event(&mut self.state, &event);
            }
            InputEvent::PointerMotionAbsolute { event } => {
                let width = self.state.output_size.w.max(1);
                let height = self.state.output_size.h.max(1);
                let location: Point<f64, Logical> =
                    (event.x_transformed(width), event.y_transformed(height)).into();
                self.state.pointer_location = location;

                let focus = self.state.window_at(location).and_then(|(id, local)| {
                    self.state
                        .surface_for(id)
                        .map(|surface| (surface.clone(), local))
                });

                let pointer = self.state.pointer.clone();
                pointer.motion(
                    &mut self.state,
                    focus,
                    &MotionEvent {
                        location,
                        serial: 0.into(),
                        time: event.time() as u32,
                    },
                );
                pointer.frame(&mut self.state);
            }
            InputEvent::PointerButton { event } => {
                let location = self.state.pointer_location;
                let Some((id, local)) = self.state.window_at(location) else {
                    return;
                };

                self.state.focus_window(id);

                let focus = self
                    .state
                    .surface_for(id)
                    .cloned()
                    .map(|surface| (surface, local));
                let pointer = self.state.pointer.clone();
                pointer.motion(
                    &mut self.state,
                    focus,
                    &MotionEvent {
                        location,
                        serial: 0.into(),
                        time: event.time() as u32,
                    },
                );
                pointer.button(
                    &mut self.state,
                    &ButtonEvent {
                        serial: 0.into(),
                        time: event.time() as u32,
                        button: event.button_code(),
                        state: event.state(),
                    },
                );
                pointer.frame(&mut self.state);
            }
            InputEvent::PointerAxis { event } => {
                let horizontal = event.amount(Axis::Horizontal).unwrap_or(0.0);
                let vertical = event.amount(Axis::Vertical).unwrap_or(0.0);
                let horizontal_v120 = event.amount_v120(Axis::Horizontal).map(|v| v as i32);
                let vertical_v120 = event.amount_v120(Axis::Vertical).map(|v| v as i32);
                let frame = AxisFrame {
                    source: Some(event.source()),
                    relative_direction: (
                        AxisRelativeDirection::Identical,
                        AxisRelativeDirection::Identical,
                    ),
                    time: event.time() as u32,
                    axis: (horizontal, vertical),
                    v120: horizontal_v120.zip(vertical_v120),
                    stop: (false, false),
                };

                let pointer = self.state.pointer.clone();
                pointer.axis(&mut self.state, frame);
                pointer.frame(&mut self.state);
            }
            _ => {}
        }
    }

    fn accept_clients(&mut self) -> std::io::Result<()> {
        while let Some(stream) = self.listener.accept()? {
            let mut handle = self.display.handle();
            let client = handle.insert_client(stream, Arc::new(ClientState::default()))?;
            self.clients.push(client);
        }

        Ok(())
    }

    fn dispatch_wayland(&mut self) -> std::io::Result<()> {
        self.display.dispatch_clients(&mut self.state)?;
        self.display.flush_clients()?;
        Ok(())
    }
}

fn render(
    backend: &mut WinitGraphicsBackend<GlesRenderer>,
    state: &mut State,
) -> Result<(), Box<dyn std::error::Error>> {
    let size = backend.window_size();
    if size.w <= 0 || size.h <= 0 {
        return Ok(());
    }

    state.update_output_size((size.w, size.h).into());
    let damage = Rectangle::from_size(size);

    let border_width = state.config.appearance.border_width;
    let mut border_elements = Vec::new();
    if border_width > 0 {
        for window in &state.window_manager.windows {
            let Some(rect) = state.window_rects.get(&window.id) else {
                continue;
            };
            let color = if state.window_manager.focused == Some(window.id) {
                state.focused_border_color
            } else {
                state.unfocused_border_color
            };
            border_elements.push(SolidColorRenderElement::new(
                Id::new(),
                Rectangle::new(
                    (rect.x, rect.y).into(),
                    (rect.width as i32, rect.height as i32).into(),
                ),
                CommitCounter::default(),
                color,
                Kind::Unspecified,
            ));
        }
    }

    let (renderer, mut framebuffer) = backend.bind()?;
    let mut surface_elements = Vec::new();
    for window in &state.window_manager.windows {
        let Some(surface) = state.surfaces.get(&window.id) else {
            continue;
        };
        let Some(rect) = state.window_rects.get(&window.id) else {
            continue;
        };
        let inset = border_width.min(rect.width / 2).min(rect.height / 2) as i32;
        surface_elements.extend(render_elements_from_surface_tree::<
            GlesRenderer,
            WaylandSurfaceRenderElement<GlesRenderer>,
        >(
            renderer,
            surface.wl_surface(),
            (rect.x + inset, rect.y + inset),
            1.0,
            1.0,
            Kind::Unspecified,
        ));
    }

    let mut frame = renderer.render(&mut framebuffer, size, Transform::Flipped180)?;
    frame.clear(state.background_color, &[damage])?;
    draw_render_elements::<GlesRenderer, f64, SolidColorRenderElement>(
        &mut frame,
        1.0,
        &border_elements,
        &[damage],
    )?;
    draw_render_elements::<GlesRenderer, f64, WaylandSurfaceRenderElement<GlesRenderer>>(
        &mut frame,
        1.0,
        &surface_elements,
        &[damage],
    )?;
    let _ = frame.finish()?;
    drop(framebuffer);

    let time = state.start_time.elapsed().as_millis() as u32;
    for window in &state.window_manager.windows {
        if let Some(surface) = state.surfaces.get(&window.id) {
            send_frames_surface_tree(surface.wl_surface(), time);
        }
    }

    backend.submit(Some(&[damage]))?;
    Ok(())
}

fn send_frames_surface_tree(surface: &WlSurface, time: u32) {
    with_surface_tree_downward(
        surface,
        (),
        |_, _, &()| TraversalAction::DoChildren(()),
        |_surface, states, &()| {
            for callback in states
                .cached_state
                .get::<SurfaceAttributes>()
                .current()
                .frame_callbacks
                .drain(..)
            {
                callback.done(time);
            }
        },
        |_, _, &()| true,
    );
}
