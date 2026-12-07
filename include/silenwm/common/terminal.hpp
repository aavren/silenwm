#pragma once

#include <array>
#include <string>
#include <string_view>

namespace silenwm {

struct TerminalApplication {
    std::string_view executable;
    std::string_view name;
    bool needs_xwayland = false;
};

inline constexpr std::array terminals{
    TerminalApplication{"kitty", "Kitty"},
    TerminalApplication{"foot", "Foot"},
    TerminalApplication{"ghostty", "Ghostty"},
    TerminalApplication{"alacritty", "Alacritty"},
    TerminalApplication{"wezterm", "WezTerm"},
    TerminalApplication{"konsole", "Konsole"},
    TerminalApplication{"ptyxis", "Ptyxis"},
    TerminalApplication{"kgx", "GNOME Console"},
    TerminalApplication{"gnome-terminal", "GNOME Terminal"},
    TerminalApplication{"cosmic-term", "COSMIC Terminal"},
    TerminalApplication{"xfce4-terminal", "Xfce Terminal"},
    TerminalApplication{"qterminal", "QTerminal"},
    TerminalApplication{"tilix", "Tilix"},
    TerminalApplication{"terminator", "Terminator"},
    TerminalApplication{"mate-terminal", "MATE Terminal"},
    TerminalApplication{"rio", "Rio"},
    TerminalApplication{"lxterminal", "LXTerminal", true},
    TerminalApplication{"x-terminal-emulator", "System terminal alternative", true},
    TerminalApplication{"xterm", "XTerm", true},
    TerminalApplication{"st", "st", true},
};

std::string terminal_executable(std::string_view executable);
bool valid_terminal_preference(std::string_view value);

} // namespace silenwm
