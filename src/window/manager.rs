// Window manager
use super::window::{Window, WindowId, WindowMode};

pub struct WindowManager {
    pub windows: Vec<Window>,
    pub focused: Option<WindowId>,
}

impl WindowManager {
    pub fn new() -> Self {
        Self {
            windows: Vec::new(),
            focused: None,
        }
    }

    pub fn add_window(&mut self, window: Window) {
        let id = window.id;

        self.windows.push(window);
        self.focused = Some(id);
    }

    pub fn remove_window(&mut self, id: WindowId) {
        self.windows.retain(|window| window.id != id);

        if self.focused == Some(id) {
            self.focused = self.windows.last().map(|w| w.id);
        }
    }

    pub fn tiled_windows(&self) -> Vec<&Window> {
        self.windows
            .iter()
            .filter(|window| window.mode == WindowMode::Tiled)
            .collect()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn window(id: u64) -> Window {
        Window {
            id: WindowId(id),
            title: format!("Window {id}"),
            mode: WindowMode::Tiled,
        }
    }

    #[test]
    fn adding_a_window_focuses_it() {
        let mut manager = WindowManager::new();
        manager.add_window(window(1));
        manager.add_window(window(2));
        assert_eq!(manager.focused, Some(WindowId(2)));
        assert_eq!(
            manager
                .windows
                .iter()
                .find(|window| window.id == WindowId(2))
                .unwrap()
                .title,
            "Window 2"
        );
    }

    #[test]
    fn removing_the_focused_window_focuses_another() {
        let mut manager = WindowManager::new();
        manager.add_window(window(1));
        manager.add_window(window(2));
        manager.remove_window(WindowId(2));
        assert_eq!(manager.focused, Some(WindowId(1)));
    }

    #[test]
    fn removing_the_last_window_clears_focus() {
        let mut manager = WindowManager::new();
        manager.add_window(window(1));
        manager.remove_window(WindowId(1));
        assert_eq!(manager.focused, None);
        assert!(manager.tiled_windows().is_empty());
    }
}
