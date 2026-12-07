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

IpcClient::IpcClient() = default;

IpcClient::~IpcClient() {
    disconnect();
}

bool IpcClient::connect(const std::string& socket_path) {
    if (connected_) return true;

    // Find socket if not provided
    std::string path = socket_path;
    if (path.empty()) {
        const char* runtime_dir = std::getenv("XDG_RUNTIME_DIR");
        if (!runtime_dir) runtime_dir = "/tmp";
        // Try to find existing socket
        // In practice, you'd scan the directory for silenwm-ipc-*.sock
        path = std::string(runtime_dir) + "/silenwm-ipc.sock";
    }

    socket_fd_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (socket_fd_ < 0) {
        LOG_ERROR("Failed to create IPC client socket: {}", strerror(errno));
        return false;
    }

    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, path.c_str(), sizeof(addr.sun_path) - 1);

    if (::connect(socket_fd_, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        LOG_ERROR("Failed to connect to IPC socket {}: {}", path, strerror(errno));
        close(socket_fd_);
        socket_fd_ = -1;
        return false;
    }

    socket_path_ = path;
    connected_ = true;

    // Start receive thread
    receive_thread_ = std::thread(&IpcClient::receive_loop, this);

    if (connected_callback_) connected_callback_();
    LOG_INFO("IPC client connected to {}", path);
    return true;
}

void IpcClient::disconnect() {
    if (!connected_) return;

    connected_ = false;

    if (socket_fd_ >= 0) {
        close(socket_fd_);
        socket_fd_ = -1;
    }

    if (receive_thread_.joinable()) {
        receive_thread_.join();
    }

    if (disconnected_callback_) disconnected_callback_();
    LOG_INFO("IPC client disconnected");
}

bool IpcClient::send_event(const std::string& event, const std::string& payload) {
    if (!connected_) return false;

    Json::Value msg;
    msg["event"] = event;
    msg["payload"] = payload;

    Json::StreamWriterBuilder writer;
    std::string json = Json::writeString(writer, msg) + "\n";

    ssize_t n = send(socket_fd_, json.c_str(), json.size(), MSG_NOSIGNAL);
    return n == static_cast<ssize_t>(json.size());
}

std::optional<std::string> IpcClient::request(const std::string& request, const std::string& payload, int timeout_ms) {
    if (!connected_) return std::nullopt;

    static std::atomic<uint32_t> serial_counter{1};
    uint32_t serial = serial_counter++;

    Json::Value msg;
    msg["event"] = request;
    msg["payload"] = payload;
    msg["serial"] = serial;

    Json::StreamWriterBuilder writer;
    std::string json = Json::writeString(writer, msg) + "\n";

    if (send(socket_fd_, json.c_str(), json.size(), MSG_NOSIGNAL) != static_cast<ssize_t>(json.size())) {
        return std::nullopt;
    }

    // Wait for response (simplified - in practice use condition variable)
    auto start = std::chrono::steady_clock::now();
    while (connected_) {
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        if (elapsed > timeout_ms) break;

        // In a real implementation, you'd use a condition variable
        // For now, just sleep
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    return std::nullopt;  // Simplified
}

void IpcClient::subscribe(const std::string& event, EventCallback cb) {
    std::lock_guard<std::mutex> lock(callbacks_mutex_);
    event_callbacks_[event].push_back(std::move(cb));
}

void IpcClient::unsubscribe(const std::string& event) {
    std::lock_guard<std::mutex> lock(callbacks_mutex_);
    event_callbacks_.erase(event);
}

void IpcClient::receive_loop() {
    char buffer[4096];
    std::string message_buffer;

    while (connected_) {
        ssize_t n = recv(socket_fd_, buffer, sizeof(buffer) - 1, 0);
        if (n <= 0) {
            if (connected_) {
                LOG_WARN("IPC connection lost: {}", n == 0 ? "closed" : strerror(errno));
            }
            break;
        }

        buffer[n] = '\0';
        message_buffer += buffer;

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

                handle_message(msg);
            } catch (const std::exception& e) {
                LOG_ERROR("IPC message handling error: {}", e.what());
            }
        }
    }

    connected_ = false;
    if (disconnected_callback_) disconnected_callback_();
}

void IpcClient::handle_message(const IpcMessage& msg) {
    std::lock_guard<std::mutex> lock(callbacks_mutex_);

    auto it = event_callbacks_.find(msg.event);
    if (it != event_callbacks_.end()) {
        for (const auto& cb : it->second) {
            try {
                cb(msg);
            } catch (const std::exception& e) {
                LOG_ERROR("IPC event callback failed: {}", e.what());
            }
        }
    }
}

}  // namespace silenwm