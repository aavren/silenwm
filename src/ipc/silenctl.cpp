#include <json/json.h>
#include "silenwm/version.hpp"

#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

constexpr std::string_view usage = R"(Usage: silenctl [--socket PATH] COMMAND

  state
  settings
  set-settings '{"panel":{"height":32}}'
  open-launcher
  open-terminal
  open-switcher
  screenshot region|monitor|window|all|cancel
  focus-window ID
  close-window ID
  toggle-floating ID
  toggle-fullscreen ID
  focus-workspace INDEX [OUTPUT]
  move-window-to-workspace ID INDEX
  launch 'COMMAND'
  reload-config
  quit

Workspace indices start at zero. Window IDs and output names come from state.
)";

class Connection {
public:
    explicit Connection(int fd) : fd_(fd) {}
    ~Connection() { close(fd_); }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    int fd() const { return fd_; }

private:
    int fd_;
};

std::string socket_path() {
    if (const char* path = std::getenv("SILENWM_SOCKET"); path && *path) {
        return path;
    }
    const char* runtime = std::getenv("XDG_RUNTIME_DIR");
    if (!runtime || !*runtime) {
        throw std::runtime_error("Set XDG_RUNTIME_DIR or specify --socket PATH");
    }

    std::filesystem::path match;
    for (const auto& entry : std::filesystem::directory_iterator(runtime)) {
        const auto name = entry.path().filename().string();
        if (!name.starts_with("silenwm-ipc-") || !name.ends_with(".sock") ||
            !std::filesystem::is_socket(entry.symlink_status())) {
            continue;
        }
        if (!match.empty()) {
            throw std::runtime_error("Multiple SilenWM sockets found. Specify --socket PATH");
        }
        match = entry.path();
    }
    if (match.empty()) {
        throw std::runtime_error("No SilenWM socket found in XDG_RUNTIME_DIR");
    }
    return match.string();
}

int number(std::string_view value, int minimum) {
    int result = 0;
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), result);
    if (error != std::errc{} || end != value.data() + value.size() || result < minimum) {
        throw std::runtime_error("Invalid window ID or workspace index: " + std::string(value));
    }
    return result;
}

Json::Value request_from(const std::vector<std::string_view>& args) {
    if (!args.empty()) {
        const auto command = args[0];
        Json::Value request(Json::objectValue);
        if (args.size() == 1 && (command == "state" || command == "reload-config" ||
                                 command == "quit")) {
            request["command"] = command == "state" ? "get_state" :
                                 command == "quit" ? "quit" : "reload_config";
            return request;
        }
        if (args.size() == 1 && (command == "settings" || command == "open-launcher" ||
                                 command == "open-switcher" || command == "open-terminal")) {
            request["command"] = command == "settings" ? "get_settings" :
                command == "open-switcher" ? "open_switcher" :
                command == "open-terminal" ? "open_terminal" : "open_launcher";
            return request;
        }
        if (args.size() == 2 && command == "screenshot") {
            request["command"] = "screenshot";
            request["mode"] = std::string(args[1]);
            return request;
        }
        if (args.size() == 2 && command == "set-settings") {
            Json::CharReaderBuilder reader;
            reader["failIfExtra"] = true;
            reader["rejectDupKeys"] = true;
            const auto parser = std::unique_ptr<Json::CharReader>(reader.newCharReader());
            Json::Value changes;
            const auto text = args[1];
            if (!parser->parse(text.data(), text.data() + text.size(), &changes, nullptr) || !changes.isObject())
                throw std::runtime_error("Expected a JSON settings object");
            request["command"] = "set_settings";
            request["changes"] = std::move(changes);
            return request;
        }
        if (args.size() == 2 && (command == "focus-window" || command == "close-window" ||
                                 command == "toggle-floating" || command == "toggle-fullscreen")) {
            std::string wire_name(command);
            wire_name[wire_name.find('-')] = '_';
            request["command"] = wire_name;
            request["id"] = number(args[1], 1);
            return request;
        }
        if ((args.size() == 2 || args.size() == 3) && command == "focus-workspace") {
            request["command"] = "focus_workspace";
            request["index"] = number(args[1], 0);
            if (args.size() == 3) {
                request["output"] = std::string(args[2]);
            }
            return request;
        }
        if (args.size() == 3 && command == "move-window-to-workspace") {
            request["command"] = "move_window_to_workspace";
            request["id"] = number(args[1], 1);
            request["index"] = number(args[2], 0);
            return request;
        }
        if (args.size() == 2 && command == "launch" && !args[1].empty()) {
            request["command"] = "launch";
            request["exec"] = std::string(args[1]);
            return request;
        }
    }
    throw std::runtime_error(std::string(usage));
}

void send_request(int fd, const Json::Value& request) {
    Json::StreamWriterBuilder writer;
    writer["indentation"] = "";
    const std::string line = Json::writeString(writer, request) + '\n';
    std::string_view remaining(line);
    while (!remaining.empty()) {
        const auto count = send(fd, remaining.data(), remaining.size(), MSG_NOSIGNAL);
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            throw std::runtime_error("Could not send request");
        }
        remaining.remove_prefix(static_cast<size_t>(count));
    }
}

int receive_reply(int fd, bool want_state) {
    Json::CharReaderBuilder reader;
    reader["failIfExtra"] = true;
    const auto parser = std::unique_ptr<Json::CharReader>(reader.newCharReader());
    std::string pending;
    char buffer[8192];
    while (true) {
        const auto count = recv(fd, buffer, sizeof(buffer), 0);
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count < 0) {
            throw std::system_error(errno, std::generic_category(), "Receiving IPC reply");
        }
        if (count == 0) {
            throw std::runtime_error("Compositor disconnected before replying");
        }
        pending.append(buffer, static_cast<size_t>(count));
        if (pending.size() > 2 * 1024 * 1024) {
            throw std::runtime_error("IPC message exceeds the size limit");
        }
        for (auto end = pending.find('\n'); end != std::string::npos; end = pending.find('\n')) {
            Json::Value reply;
            if (!parser->parse(pending.data(), pending.data() + end, &reply, nullptr) ||
                !reply.isObject()) {
                throw std::runtime_error("Invalid IPC reply");
            }
            if (want_state && reply["type"] == "state") {
                std::cout << pending.substr(0, end) << '\n';
                return 0;
            }
            if (!want_state && reply["ok"].isBool()) {
                if (!reply["ok"].asBool()) {
                    throw std::runtime_error(reply["error"].isString()
                        ? reply["error"].asString() : "Compositor rejected the command");
                }
                std::cout << pending.substr(0, end) << '\n';
                return 0;
            }
            pending.erase(0, end + 1);
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        std::vector<std::string_view> args(argv + 1, argv + argc);
        if (args.size() == 1 && args[0] == "--version") {
            std::cout << "silenctl " << silenwm::build::version;
            if (silenwm::build::revision[0]) std::cout << " (" << silenwm::build::revision << ')';
            std::cout << '\n';
            return 0;
        }
        if (args.size() == 1 && (args[0] == "--help" || args[0] == "-h")) {
            std::cout << usage;
            return 0;
        }
        std::string path;
        if (args.size() >= 2 && args[0] == "--socket" && !args[1].empty()) {
            path = args[1];
            args.erase(args.begin(), args.begin() + 2);
        }
        const auto request = request_from(args);
        if (path.empty()) {
            path = socket_path();
        }

        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        if (path.size() >= sizeof(address.sun_path)) {
            throw std::runtime_error("IPC socket path is too long");
        }
        path.copy(address.sun_path, path.size());

        const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) {
            throw std::system_error(errno, std::generic_category(), "Creating IPC socket");
        }
        Connection connection(fd);
        const timeval timeout{5, 0};
        if (setsockopt(connection.fd(), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0 ||
            setsockopt(connection.fd(), SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) < 0 ||
            connect(connection.fd(), reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
            throw std::system_error(errno, std::generic_category(), path);
        }

        const bool want_state = request["command"] == "get_state";
        if (!want_state) {
            send_request(connection.fd(), request);
        }
        return receive_reply(connection.fd(), want_state);
    } catch (const std::exception& error) {
        std::cerr << "silenctl: " << error.what() << '\n';
        return 1;
    }
}
