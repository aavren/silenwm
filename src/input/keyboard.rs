use smithay::{
    backend::{
        input::{Event, KeyState, KeyboardKeyEvent},
        winit::WinitKeyboardInputEvent,
    },
    input::keyboard::{FilterResult, Keysym, ModifiersState, xkb},
};

use crate::state::State;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
struct Shortcut {
    ctrl: bool,
    alt: bool,
    shift: bool,
    logo: bool,
    keysym: Keysym,
}

pub fn handle_keyboard_event(state: &mut State, event: &WinitKeyboardInputEvent) {
    let keyboard = state.keyboard.clone();
    let pressed = event.state() == KeyState::Pressed;
    let time = event.time() as u32;

    keyboard.input::<(), _>(
        state,
        event.key_code(),
        event.state(),
        0.into(),
        time,
        |state, modifiers, key| {
            if pressed && handle_shortcut(state, modifiers, key.modified_sym()) {
                FilterResult::Intercept(())
            } else {
                FilterResult::Forward
            }
        },
    );
}

fn handle_shortcut(state: &mut State, modifiers: &ModifiersState, sym: Keysym) -> bool {
    if shortcut_matches(&state.config.keybindings.terminal, modifiers, sym) {
        state.spawn_terminal();
        return true;
    }

    if shortcut_matches(&state.config.keybindings.close_window, modifiers, sym) {
        state.close_focused();
        return true;
    }

    false
}

fn shortcut_matches(shortcut: &str, modifiers: &ModifiersState, sym: Keysym) -> bool {
    let Some(shortcut) = parse_shortcut(shortcut) else {
        return false;
    };

    shortcut.ctrl == modifiers.ctrl
        && shortcut.alt == modifiers.alt
        && shortcut.shift == modifiers.shift
        && shortcut.logo == modifiers.logo
        && normalize_keysym(shortcut.keysym) == normalize_keysym(sym)
}

fn parse_shortcut(shortcut: &str) -> Option<Shortcut> {
    let mut ctrl = false;
    let mut alt = false;
    let mut shift = false;
    let mut logo = false;
    let mut key = None;

    for part in shortcut
        .split('+')
        .map(str::trim)
        .filter(|part| !part.is_empty())
    {
        match part.to_ascii_lowercase().as_str() {
            "ctrl" | "control" => ctrl = true,
            "alt" => alt = true,
            "shift" => shift = true,
            "super" | "logo" | "meta" => logo = true,
            _ => key = Some(part),
        }
    }

    let key = key?;
    let keysym = xkb::keysym_from_name(key, xkb::KEYSYM_CASE_INSENSITIVE);
    if keysym == Keysym::NoSymbol {
        return None;
    }

    Some(Shortcut {
        ctrl,
        alt,
        shift,
        logo,
        keysym,
    })
}

fn normalize_keysym(keysym: Keysym) -> Keysym {
    let raw = u32::from(keysym);
    if (u32::from(b'A')..=u32::from(b'Z')).contains(&raw) {
        Keysym::from(raw + (u32::from(b'a') - u32::from(b'A')))
    } else {
        keysym
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_super_return() {
        let shortcut = parse_shortcut("Super+Return").unwrap();
        assert!(shortcut.logo);
        assert!(!shortcut.ctrl);
        assert_eq!(
            shortcut.keysym,
            xkb::keysym_from_name("Return", xkb::KEYSYM_NO_FLAGS)
        );
    }

    #[test]
    fn matches_modifiers_exactly() {
        let modifiers = ModifiersState {
            logo: true,
            ..ModifiersState::default()
        };
        let return_sym = xkb::keysym_from_name("Return", xkb::KEYSYM_NO_FLAGS);
        assert!(shortcut_matches("Super+Return", &modifiers, return_sym));
        assert!(!shortcut_matches("Ctrl+Return", &modifiers, return_sym));
    }

    #[test]
    fn letter_shortcuts_ignore_case() {
        let modifiers = ModifiersState {
            logo: true,
            ..ModifiersState::default()
        };
        let q = xkb::keysym_from_name("q", xkb::KEYSYM_NO_FLAGS);
        assert!(shortcut_matches("Super+Q", &modifiers, q));
    }

    #[test]
    fn invalid_shortcuts_do_not_match() {
        let modifiers = ModifiersState::default();
        let sym = xkb::keysym_from_name("Return", xkb::KEYSYM_NO_FLAGS);
        assert!(!shortcut_matches("Super+NotAKey", &modifiers, sym));
        assert!(!shortcut_matches("", &modifiers, sym));
    }
}
