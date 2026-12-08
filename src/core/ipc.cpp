#include "silenwm/core/ipc.hpp"
#include "silenwm/core/compositor.hpp"
#include "silenwm/common/settings.hpp"
#include "silenwm/common/logging.hpp"

#include <json/json.h>
#include <wayland-server-core.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

namespace silenwm {

namespace {

constexpr std::size_t max_request_bytes = 16 * 1024;
constexpr std::size_t max_pending_bytes = 1024 * 1024;
constexpr std::size_t max_clients = 64;

std::string json_line(const Json::Value& value) {
    Json::StreamWriterBuilder writer;
    writer["indentation"] = "";
    return Json::writeString(writer, value) + "\n";
}

}  // namespace

// ---------------------------------------------------------------------------
// IPC server
// ---------------------------------------------------------------------------

IpcServer::IpcServer(Compositor* compositor) : compositor_(compositor) {}

IpcServer::~IpcServer() {
    stop();
}

bool IpcServer::start() {
    const char* runtime_dir = getenv("XDG_RUNTIME_DIR");
    struct stat runtime_info{};
    if (!runtime_dir || runtime_dir[0] != '/' || stat(runtime_dir, &runtime_info) < 0 ||
        !S_ISDIR(runtime_info.st_mode) || runtime_info.st_uid != geteuid() ||
        (runtime_info.st_mode & 0777) != 0700) {
        log_error("IPC requires an owned XDG_RUNTIME_DIR with mode 0700");
        return false;
    }
    const std::string path = std::string(runtime_dir) + "/silenwm-ipc-" +
                             std::to_string(getpid()) + ".sock";

    listen_fd_ = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (listen_fd_ < 0) {
        log_error("IPC socket() failed: {}", strerror(errno));
        return false;
    }

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof(addr.sun_path)) {
        log_error("IPC socket path too long: {}", path);
        close(listen_fd_);
        listen_fd_ = -1;
        return false;
    }
    path.copy(addr.sun_path, path.size());
    if (bind(listen_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        log_error("IPC bind({}) failed: {}", path, strerror(errno));
        close(listen_fd_);
        listen_fd_ = -1;
        return false;
    }
    socket_path_ = path;
    if (chmod(path.c_str(), 0600) < 0 || listen(listen_fd_, 8) < 0) {
        log_error("Failed to prepare IPC socket: {}", strerror(errno));
        stop();
        return false;
    }

    wl_event_loop* loop = wl_display_get_event_loop(compositor_->display());
    listen_source_ = wl_event_loop_add_fd(loop, listen_fd_, WL_EVENT_READABLE,
                                          handle_accept, this);
    if (!listen_source_) {
        log_error("Failed to add IPC listener to event loop");
        stop();
        return false;
    }
    log_info("IPC listening on {}", socket_path_);
    return true;
}

void IpcServer::stop() {
    for (auto& client : clients_) {
        if (client->source) {
            wl_event_source_remove(client->source);
            client->source = nullptr;
        }
        if (client->fd >= 0) {
            close(client->fd);
            client->fd = -1;
        }
    }
    clients_.clear();
    if (listen_source_) {
        wl_event_source_remove(listen_source_);
        listen_source_ = nullptr;
    }
    if (listen_fd_ >= 0) {
        close(listen_fd_);
        listen_fd_ = -1;
    }
    if (!socket_path_.empty()) {
        unlink(socket_path_.c_str());
        socket_path_.clear();
    }
}

int IpcServer::handle_accept(int fd, uint32_t mask, void* data) {
    (void)mask;
    auto* server = static_cast<IpcServer*>(data);
    for (std::size_t accepted = 0; accepted < max_clients; ++accepted) {
        int client_fd = accept4(fd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (client_fd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            return 0;
        }
        ucred peer{};
        socklen_t length = sizeof(peer);
        if (server->clients_.size() >= max_clients ||
            getsockopt(client_fd, SOL_SOCKET, SO_PEERCRED, &peer, &length) < 0 ||
            peer.uid != geteuid()) {
            close(client_fd);
            continue;
        }
        auto client = std::make_unique<Client>();
        client->fd = client_fd;
        wl_event_loop* loop = wl_display_get_event_loop(server->compositor_->display());
        client->source = wl_event_loop_add_fd(loop, client_fd, WL_EVENT_READABLE,
                                              handle_client, server);
        if (!client->source) {
            close(client_fd);
            continue;
        }
        server->clients_.push_back(std::move(client));
        server->send_line(*server->clients_.back(), server->compositor_->state_json() + "\n");
    }
    return 0;
}

int IpcServer::handle_client(int fd, uint32_t mask, void* data) {
    auto* server = static_cast<IpcServer*>(data);
    auto it = std::find_if(server->clients_.begin(), server->clients_.end(),
                           [fd](const auto& client) { return client->fd == fd; });
    if (it == server->clients_.end()) {
        return 0;
    }
    Client& client = **it;
    if (client.closing || (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR))) {
        server->remove_client(fd);
        return 0;
    }

    if (mask & WL_EVENT_WRITABLE) {
        server->flush(client);
    }
    if ((mask & WL_EVENT_READABLE) && !client.closing) {
        char buffer[4096];
        const ssize_t count = read(fd, buffer, sizeof(buffer));
        if (count == 0 || (count < 0 && errno != EINTR && errno != EAGAIN &&
                           errno != EWOULDBLOCK)) {
            server->remove_client(fd);
            return 0;
        }
        if (count > 0) {
            client.inbuf.append(buffer, static_cast<std::size_t>(count));
            auto newline = client.inbuf.find('\n');
            while (!client.closing && newline < max_request_bytes) {
                if (newline > 0) {
                    server->send_line(client, server->process_line(client.inbuf.substr(0, newline)));
                }
                client.inbuf.erase(0, newline + 1);
                newline = client.inbuf.find('\n');
            }
            if (client.inbuf.size() >= max_request_bytes) {
                client.closing = true;
            }
        }
    }
    if (client.closing) {
        server->remove_client(fd);
    }
    return 0;
}

std::string IpcServer::process_line(const std::string& line) {
    Json::CharReaderBuilder reader;
    reader["failIfExtra"] = true;
    reader["rejectDupKeys"] = true;
    reader["stackLimit"] = 32;
    Json::Value root;
    const auto parser = std::unique_ptr<Json::CharReader>(reader.newCharReader());
    try {
        if (!parser->parse(line.data(), line.data() + line.size(), &root, nullptr)) {
            root = Json::Value();
        }
    } catch (const Json::Exception&) {
        root = Json::Value();
    }
    if (!root.isObject() || !root["command"].isString() ||
        (root.isMember("id") && !root["id"].isInt()) ||
        (root.isMember("index") && !root["index"].isInt()) ||
        (root.isMember("output") && !root["output"].isString()) ||
        (root.isMember("exec") && !root["exec"].isString())) {
        Json::Value reply;
        reply["ok"] = false;
        reply["error"] = "invalid IPC request";
        return json_line(reply);
    }

    const std::string command = root.get("command", "").asString();
    log_debug("IPC command: {}", command);
    bool ok = false;
    std::string response;

    if (command == "get_state") {
        return compositor_->state_json() + "\n";
    }
    if (command == "get_settings") {
        Json::Value reply;
        reply["ok"] = true;
        reply["settings"] = settings_values(compositor_->config());
        return json_line(reply);
    }
    if (command == "set_settings") {
        ok = compositor_->set_settings(root["changes"], response);
    } else if (command == "identify_outputs") {
        ok = compositor_->identify_outputs();
    } else if (command == "try_display") {
        ok = compositor_->try_display(root, response);
    } else if (command == "confirm_display" || command == "revert_display") {
        ok = compositor_->finish_display(command == "confirm_display", response);
    } else if (command == "record_shortcut") {
        ok = root["active"].isBool() && compositor_->record_shortcut(root["active"].asBool());
    } else if (command == "focus_window") {
        ok = compositor_->focus_view(root.get("id", 0).asInt());
    } else if (command == "close_window") {
        ok = compositor_->close_view(root.get("id", 0).asInt());
    } else if (command == "toggle_floating") {
        ok = compositor_->toggle_floating(root.get("id", 0).asInt());
    } else if (command == "toggle_fullscreen") {
        ok = compositor_->toggle_fullscreen(root.get("id", 0).asInt());
    } else if (command == "focus_workspace") {
        ok = compositor_->focus_workspace(root.get("index", -1).asInt(),
                                          root.get("output", "").asString());
    } else if (command == "move_window_to_workspace") {
        ok = compositor_->move_view_to_workspace(root.get("id", 0).asInt(),
                                                 root.get("index", -1).asInt());
    } else if (command == "screenshot") {
        ok = root["mode"].isString() && compositor_->screenshot(root["mode"].asString(), response);
    } else if (command == "open_switcher") {
        ok = compositor_->open_switcher();
    } else if (command == "open_launcher") {
        ok = compositor_->open_launcher();
        if (!ok) response = "Could not start the configured launcher. Verify Nocturne with just check or just install.";
    } else if (command == "open_terminal") {
        ok = compositor_->open_terminal();
        if (!ok) response = "Could not start an installed terminal emulator";
    } else if (command == "launch") {
        ok = compositor_->launch(root.get("exec", "").asString());
    } else if (command == "reload_config") {
        ok = compositor_->reload_config();
    } else if (command == "quit") {
        ok = true;
    } else {
        response = "unknown command: " + command;
    }

    Json::Value reply;
    reply["ok"] = ok;
    if (!ok) {
        reply["error"] = response.empty() ? "command could not be applied" : response;
    }
    if (command == "quit") {
        compositor_->quit();
    }
    return json_line(reply);
}

void IpcServer::send_line(Client& client, const std::string& line) {
    if (client.closing) {
        return;
    }
    client.outbuf.erase(0, client.sent);
    client.sent = 0;
    if (line.size() > max_pending_bytes - client.outbuf.size()) {
        client.closing = true;
        shutdown(client.fd, SHUT_RDWR);
        return;
    }
    client.outbuf += line;
    flush(client);
}

void IpcServer::flush(Client& client) {
    while (client.sent < client.outbuf.size()) {
        const ssize_t count = send(client.fd, client.outbuf.data() + client.sent,
                                   client.outbuf.size() - client.sent, MSG_NOSIGNAL);
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            wl_event_source_fd_update(client.source, WL_EVENT_READABLE | WL_EVENT_WRITABLE);
            return;
        }
        if (count <= 0) {
            client.closing = true;
            shutdown(client.fd, SHUT_RDWR);
            return;
        }
        client.sent += static_cast<std::size_t>(count);
    }
    client.outbuf.clear();
    client.sent = 0;
    wl_event_source_fd_update(client.source, WL_EVENT_READABLE);
}

void IpcServer::remove_client(int fd) {
    clients_.erase(
        std::remove_if(clients_.begin(), clients_.end(),
                       [fd](const std::unique_ptr<Client>& client) {
                           if (client->fd != fd) {
                               return false;
                           }
                           if (client->source) {
                               wl_event_source_remove(client->source);
                           }
                           close(client->fd);
                           return true;
                       }),
        clients_.end());
}

void IpcServer::broadcast_state() {
    if (clients_.empty()) {
        return;
    }
    std::string line = compositor_->state_json() + "\n";
    for (auto& client : clients_) {
        send_line(*client, line);
    }
}

void IpcServer::broadcast(const std::string& event, const std::string& json_payload) {
    if (clients_.empty()) {
        return;
    }
    Json::Value root;
    root["type"] = "event";
    root["event"] = event;
    root["payload"] = json_payload;
    Json::StreamWriterBuilder writer;
    writer["indentation"] = "";
    std::string line = Json::writeString(writer, root) + "\n";
    for (auto& client : clients_) {
        send_line(*client, line);
    }
}

}  // namespace silenwm
