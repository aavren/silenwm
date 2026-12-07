#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <optional>
#include <cctype>
#include <algorithm>
#include <cstdint>

namespace silenwm {

// String trimming
inline std::string_view ltrim(std::string_view sv) {
    auto it = std::find_if_not(sv.begin(), sv.end(), [](unsigned char c) { return std::isspace(c); });
    return std::string_view(it, sv.end());
}

inline std::string_view rtrim(std::string_view sv) {
    auto it = std::find_if_not(sv.rbegin(), sv.rend(), [](unsigned char c) { return std::isspace(c); });
    return std::string_view(sv.begin(), it.base());
}

inline std::string_view trim(std::string_view sv) {
    return ltrim(rtrim(sv));
}

inline std::string ltrim_copy(std::string s) {
    s.erase(s.begin(), std::find_if_not(s.begin(), s.end(), [](unsigned char c) { return std::isspace(c); }));
    return s;
}

inline std::string rtrim_copy(std::string s) {
    s.erase(std::find_if_not(s.rbegin(), s.rend(), [](unsigned char c) { return std::isspace(c); }).base(), s.end());
    return s;
}

inline std::string trim_copy(std::string s) {
    return ltrim_copy(rtrim_copy(std::move(s)));
}

// String splitting
inline std::vector<std::string_view> split(std::string_view sv, char delimiter) {
    std::vector<std::string_view> result;
    size_t start = 0;
    while (start < sv.size()) {
        size_t end = sv.find(delimiter, start);
        if (end == std::string_view::npos) {
            result.emplace_back(sv.substr(start));
            break;
        }
        result.emplace_back(sv.substr(start, end - start));
        start = end + 1;
    }
    return result;
}

inline std::vector<std::string> split_copy(std::string_view sv, char delimiter) {
    std::vector<std::string> result;
    size_t start = 0;
    while (start < sv.size()) {
        size_t end = sv.find(delimiter, start);
        if (end == std::string_view::npos) {
            result.emplace_back(sv.substr(start));
            break;
        }
        result.emplace_back(sv.substr(start, end - start));
        start = end + 1;
    }
    return result;
}

// Case-insensitive comparison
inline bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

inline bool starts_with(std::string_view str, std::string_view prefix) {
    return str.size() >= prefix.size() && str.compare(0, prefix.size(), prefix) == 0;
}

inline bool ends_with(std::string_view str, std::string_view suffix) {
    return str.size() >= suffix.size() && str.compare(str.size() - suffix.size(), suffix.size(), suffix) == 0;
}

inline bool starts_with_ci(std::string_view str, std::string_view prefix) {
    if (str.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(str[i])) != std::tolower(static_cast<unsigned char>(prefix[i]))) {
            return false;
        }
    }
    return true;
}

// String replacement
inline std::string replace_all(std::string str, std::string_view from, std::string_view to) {
    if (from.empty()) return str;
    size_t pos = 0;
    while ((pos = str.find(from, pos)) != std::string::npos) {
        str.replace(pos, from.size(), to);
        pos += to.size();
    }
    return str;
}

// Parse keybinding string like "Super+Shift+Return"
struct ParsedKeybinding {
    bool ctrl = false;
    bool alt = false;
    bool shift = false;
    bool super = false;
    std::string key;
};

inline std::optional<ParsedKeybinding> parse_keybinding(std::string_view str) {
    ParsedKeybinding result;
    bool has_key = false;

    for (auto part : split(str, '+')) {
        part = trim(part);
        if (part.empty()) continue;

        std::string lower;
        lower.reserve(part.size());
        for (char c : part) lower.push_back(std::tolower(static_cast<unsigned char>(c)));

        if (lower == "ctrl" || lower == "control") {
            result.ctrl = true;
        } else if (lower == "alt") {
            result.alt = true;
        } else if (lower == "shift") {
            result.shift = true;
        } else if (lower == "super" || lower == "logo" || lower == "meta") {
            result.super = true;
        } else {
            if (has_key) return std::nullopt;  // Multiple keys
            result.key = std::string(part);
            has_key = true;
        }
    }

    if (!has_key) return std::nullopt;
    return result;
}

inline bool keybinding_matches(const ParsedKeybinding& binding, bool ctrl, bool alt, bool shift, bool super, std::string_view key) {
    return binding.ctrl == ctrl &&
           binding.alt == alt &&
           binding.shift == shift &&
           binding.super == super &&
           iequals(binding.key, key);
}

// Convert xkb keysym to string
inline std::string keysym_to_string(uint32_t keysym) {
    // Common keysyms
    switch (keysym) {
        case 0xFF0D: return "Return";
        case 0xFF1B: return "Escape";
        case 0xFF09: return "Tab";
        case 0xFF08: return "BackSpace";
        case 0xFF13: return "Pause";
        case 0xFFFF: return "Delete";
        case 0xFF50: return "Home";
        case 0xFF57: return "End";
        case 0xFF55: return "Prior";  // Page Up
        case 0xFF56: return "Next";   // Page Down
        case 0xFF51: return "Left";
        case 0xFF52: return "Up";
        case 0xFF53: return "Right";
        case 0xFF54: return "Down";
        case 0xFFE1: return "Shift_L";
        case 0xFFE2: return "Shift_R";
        case 0xFFE3: return "Control_L";
        case 0xFFE4: return "Control_R";
        case 0xFFE5: return "Caps_Lock";
        case 0xFFE7: return "Meta_L";
        case 0xFFE8: return "Meta_R";
        case 0xFFE9: return "Alt_L";
        case 0xFFEA: return "Alt_R";
        case 0xFFEB: return "Super_L";
        case 0xFFEC: return "Super_R";
        case 0xFE03: return "ISO_Level3_Shift";
        case 0x0020: return "space";
        case 0x0023: return "numbersign";
        case 0x0024: return "dollar";
        case 0x0025: return "percent";
        case 0x0026: return "ampersand";
        case 0x0027: return "apostrophe";
        case 0x0028: return "parenleft";
        case 0x0029: return "parenright";
        case 0x002A: return "asterisk";
        case 0x002B: return "plus";
        case 0x002C: return "comma";
        case 0x002D: return "minus";
        case 0x002E: return "period";
        case 0x002F: return "slash";
        case 0x0030: return "0";
        case 0x0031: return "1";
        case 0x0032: return "2";
        case 0x0033: return "3";
        case 0x0034: return "4";
        case 0x0035: return "5";
        case 0x0036: return "6";
        case 0x0037: return "7";
        case 0x0038: return "8";
        case 0x0039: return "9";
        case 0x003A: return "colon";
        case 0x003B: return "semicolon";
        case 0x003C: return "less";
        case 0x003D: return "equal";
        case 0x003E: return "greater";
        case 0x003F: return "question";
        case 0x0040: return "at";
        case 0x005B: return "bracketleft";
        case 0x005C: return "backslash";
        case 0x005D: return "bracketright";
        case 0x005E: return "asciicircum";
        case 0x005F: return "underscore";
        case 0x0060: return "grave";
        case 0x007B: return "braceleft";
        case 0x007C: return "bar";
        case 0x007D: return "braceright";
        case 0x007E: return "asciitilde";
    }

    // Letters A-Z
    if (keysym >= 0x0041 && keysym <= 0x005A) {
        return std::string(1, static_cast<char>(keysym + 0x20));  // lowercase
    }

    // Letters a-z
    if (keysym >= 0x0061 && keysym <= 0x007A) {
        return std::string(1, static_cast<char>(keysym));
    }

    // Function keys F1-F35
    if (keysym >= 0xFFBE && keysym <= 0xFFDC) {
        return "F" + std::to_string(keysym - 0xFFBE + 1);
    }

    // Keypad
    if (keysym >= 0xFF80 && keysym <= 0xFFBD) {
        static const char* keypad_names[] = {
            "KP_Space", "KP_Tab", "KP_Enter", "KP_F1", "KP_F2", "KP_F3", "KP_F4",
            "KP_Home", "KP_Left", "KP_Up", "KP_Right", "KP_Down", "KP_Prior", "KP_Next",
            "KP_End", "KP_Begin", "KP_Insert", "KP_Delete", "KP_Equal", "KP_Multiply",
            "KP_Add", "KP_Separator", "KP_Subtract", "KP_Decimal", "KP_Divide",
            "KP_0", "KP_1", "KP_2", "KP_3", "KP_4", "KP_5", "KP_6", "KP_7", "KP_8", "KP_9"
        };
        int idx = keysym - 0xFF80;
        if (idx >= 0 && idx < 30) return keypad_names[idx];
    }

    return "Unknown";
}

// Parse integer with base detection
inline std::optional<int64_t> parse_int(std::string_view sv) {
    sv = trim(sv);
    if (sv.empty()) return std::nullopt;

    int base = 10;
    size_t start = 0;
    bool negative = false;

    if (sv[0] == '-') {
        negative = true;
        start = 1;
    } else if (sv[0] == '+') {
        start = 1;
    }

    if (sv.size() > start + 1 && sv[start] == '0') {
        if (std::tolower(sv[start + 1]) == 'x') {
            base = 16;
            start += 2;
        } else if (std::tolower(sv[start + 1]) == 'b') {
            base = 2;
            start += 2;
        } else {
            base = 8;
            start += 1;
        }
    }

    int64_t result = 0;
    for (size_t i = start; i < sv.size(); ++i) {
        char c = std::tolower(sv[i]);
        int digit;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
        else return std::nullopt;

        if (digit >= base) return std::nullopt;
        result = result * base + digit;
    }

    return negative ? -result : result;
}

// Format bytes human-readable
inline std::string format_bytes(uint64_t bytes) {
    const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    int unit = 0;
    double value = static_cast<double>(bytes);
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        ++unit;
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f %s", value, units[unit]);
    return std::string(buf);
}

}  // namespace silenwm