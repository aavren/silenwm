#include "silenwm/common/terminal.hpp"

#include <algorithm>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>

namespace silenwm {

std::string terminal_executable(std::string_view executable) {
    if (executable.empty()) return {};
    const auto available = [](const std::string& path) {
        struct stat info{};
        return stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode) && access(path.c_str(), X_OK) == 0;
    };
    if (executable.contains('/')) {
        const std::string path(executable);
        return available(path) ? path : std::string{};
    }
    const char* environment = std::getenv("PATH");
    std::string_view search = environment ? environment : "/usr/local/bin:/usr/bin:/bin";
    while (!search.empty()) {
        const auto end = search.find(':');
        const auto directory = search.substr(0, end);
        if (!directory.empty()) {
            std::string candidate(directory);
            candidate += '/';
            candidate += executable;
            if (available(candidate)) return candidate;
        }
        if (end == std::string_view::npos) break;
        search.remove_prefix(end + 1);
    }
    return {};
}

bool valid_terminal_preference(std::string_view value) {
    return value == "auto" || std::ranges::any_of(terminals, [value](const auto& terminal) {
        return terminal.executable == value;
    });
}

} // namespace silenwm
