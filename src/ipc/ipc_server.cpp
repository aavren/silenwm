#include "silenwm/core/ipc.hpp"
#include "silenwm/common/logging.hpp"
#include "silenwm/common/string_utils.hpp"
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <fcntl.h>
#include <cstring>
#include <json/json.h>

namespace silenwm {

IpcServer::IpcServer(Compositor* compositor) : compositor_(compositor) {}

IpcServer::~IpcServer() {
    stop();
}

bool IpcServer::start(const std::string& socket_path) {
    if (running_) return true;

    // Create socket
    server_fd_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (server_fd_ < 0) {
        LOG_ERROR("Failed to create IPC socket: {}", strerror(errno));
        return false;
    }

    // Set socket path
    if (socket_path.empty()) {
        const char* runtime_dir = std::getenv("XDG_RUNTIME_DIR");
        if (!runtime_dir) runtime_dir = "/tmp";
        socket_path_ = std::string(runtime_dir) + "/silenwm-ipc-" + std::to_string(getpid()) + ".sock";
    } else {
        socket_path_ = socket_path;
    }

    // Remove existing socket
    unlink(socket_path_.c_str());

    // Bind
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, socket_path_.c_str(), sizeof(addr.sun_path) - 1);

    if (bind(server_fd_, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        LOG_ERROR("Failed to bind IPC socket: {}", strerror(errno));
        close(server_fd_);
        server_fd_ = -1;
        return false;
    }

    //Listen
    if (listen(server_fd_, 16) < 0) {
        LOG_ERROR("Failed to listen on IPC socket: {}", strerror(errno));
        close(server_fd_);
        server_fd_ = -1;
        return false;
    }

    running_ = true;
    server_thread_ = std::thread(&IpcServer::server_loop, this);

    LOG_INFO("IPC server started on {}", socket_path_);
    return true;
}

void IpcServer::stop() {
    if (!running_) return;

    running_ = false;

    // Close server socket to unblock accept()
    if (server_fd_ >= 0) {
        close(server_fd_);
        server_fd_ = -1;
    }

    // Close all client connections
    {
        std::lock_guard<std::mutex> lock(clients_mutex_);
        for (int fd : client_fds_) {
            close(fd);
        }
        client_fds_.clear();
    }

    if (server_thread_.joinable()) {
        server_thread_.join();
    }

    unlink(socket_path_.c_str());
    LOG_INFO("IPC server stopped");
}

void IpcServer::broadcast(const std::string& event, const std::string& payload) {
    Json::Value msg;
    msg["event"] = event;
    msg["payload"] = payload;
    msg["serial"] = 0;

    Json::StreamWriterBuilder writer;
    std::string json = Json::writeString(writer, msg) + "\n";

    std::lock_guard<std::mutex> lock(clients_mutex_);
    for (int fd : client_fds_) {
        send(fd, json.c_str(), json.size(), MSG_NOSIGNAL);
    }
}

void IpcServer::send(int client_fd, const std::string& event, const std::string& payload) {
    Json::Value msg;
    msg["event"] = event;
    msg["payload"] = payload;

    Json::StreamWriterBuilder writer;
    std::string json = Json::writeString(writer, msg) + "\n";

    send(client_fd, json.c_str(), json.size(), MSG_NOSIGNAL);
}

void IpcServer::register_request_handler(const std::string& request, RequestHandler handler) {
    request_handlers_[request] = std::move(handler);
}

void IpcServer::server_loop() {
    while (running_) {
        struct sockaddr_un client_addr{};
        socklen_t client_addr_len = sizeof(client_addr);

        int client_fd = accept(server_fd_, reinterpret_cast<struct sockaddr*>(&client_addr), &client_addr_len);
        if (client_fd < 0) {
            if (running_) {
                LOG_WARN("IPC accept failed: {}", strerror(errno));
            }
            continue;
        }

        // Set non-blocking
        int flags = fcntl(client_fd, F_GETFL, 0);
        fcntl(client_fd, F_SETFL, flags | O_NONBLOCK);

        {
            std::lock_guard<std::mutex> lock(clients_mutex_);
            client_fds_.push_back(client_fd);
        }

        // Notify connect callbacks
        for (const auto& cb : connect_callbacks_) {
            try {
                cb(client_fd);
            } catch (const std::exception& e) {
                LOG_ERROR("IPC connect callback failed: {}", e.what());
            }
        }

        // Handle client in thread pool (simplified: just spawn thread)
        std::thread([this, client_fd]() {
            handle_client(client_fd);
        }).detach();
    }
}

void IpcServer::handle_client(int client_fd) {
    char buffer[4096];
    std::string message_buffer;

    while (running_) {
        ssize_t n = recv(client_fd, buffer, sizeof(buffer) - 1, 0);
        if (n <= 0) {
            break;  // Connection closed or error
        }

        buffer[n] = '\0';
        message_buffer += buffer;

        // Process complete lines
        size_t pos;
        while ((pos = message_buffer.find('\n')) != std::string::npos) {
            std::string line = message_buffer.substr(0, pos);
            message_buffer.erase(0, pos + 1);

            if (line.empty()) continue;

            try {
                Json::Value root;
                Json::CharReaderBuilder reader;
                std::string errors;
                std::istringstream iss(line);
                if (!Json::parseFromStream(reader, iss, &root, &errors)) {
                    LOG_WARN("IPC parse error: {}", errors);
                    continue;
                }

                IpcMessage msg;
                msg.event = root.get("event", "").asString();
                msg.payload = root.get("payload", "").asString();
                msg.serial = root.get("serial", 0).asUInt();

                handle_message(client_fd, msg);
            } catch (const std::exception& e) {
                LOG_ERROR("IPC message handling error: {}", e.what());
            }
        }
    }

    remove_client(client_fd);
}

void IpcServer::handle_message(int client_fd, const IpcMessage& msg) {
    // Notify message callbacks
    for (const auto& cb : message_callbacks_) {
        try {
            cb(client_fd, msg);
        } catch (const std::exception& e) {
            LOG_ERROR("IPC message callback failed: {}", e.what());
        }
    }

    // Check if it's a request
    if (msg.serial != 0) {
        std::string response = handle_request(msg.event, msg.payload);

        Json::Value reply;
        reply["event"] = msg.event + "_response";
        reply["payload"] = response;
        reply["serial"] = msg.serial;

        Json::StreamWriterBuilder writer;
        std::string json = Json::writeString(writer, reply) + "\n";
        send(client_fd, json.c_str(), json.size(), MSG_NOSIGNAL);
    }
}

std::string IpcServer::handle_request(const std::string& request, const std::string& payload) {
    auto it = request_handlers_.find(request);
    if (it != request_handlers_.end()) {
        try {
            return it->second(payload);
        } catch (const std::exception& e) {
            LOG_ERROR("IPC request handler failed: {}", e.what());
            return "{\"error\": \"" + std::string(e.what()) + "\"}";
        }
    }

    return "{\"error\": \"Unknown request: " + request + "\"}";
}

void IpcServer::remove_client(int client_fd) {
    {
        std::lock_guard<std::mutex> lock(clients_mutex_);
        auto it = std::find(client_fds_.begin(), client_fds_.end(), client_fd);
        if (it != client_fds_.end()) {
            client_fds_.erase(it);
        }
    }

    close(client_fd);

    // Notify disconnect callbacks
    for (const auto& cb : disconnect_callbacks_) {
        try {
            cb(client_fd);
        } catch (const std::exception& e) {
            LOG_ERROR("IPC disconnect callback failed: {}", e.what());
        }
    }
}

}  // namespace silenwm