#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct wl_event_source;

namespace silenwm {

class Compositor;

class IpcServer {
public:
    explicit IpcServer(Compositor* compositor);
    ~IpcServer();

    IpcServer(const IpcServer&) = delete;
    IpcServer& operator=(const IpcServer&) = delete;

    bool start();
    void stop();

    const std::string& socket_path() const { return socket_path_; }

    // Broadcast a state snapshot to every connected client.
    void broadcast_state();
    // Broadcast an arbitrary event with a raw JSON object payload.
    void broadcast(const std::string& event, const std::string& json_payload);

private:
    struct Client {
        int fd = -1;
        wl_event_source* source = nullptr;
        std::string inbuf;
        std::string outbuf;
        std::size_t sent = 0;
        bool closing = false;
    };

    static int handle_accept(int fd, uint32_t mask, void* data);
    static int handle_client(int fd, uint32_t mask, void* data);
    std::string process_line(const std::string& line);
    void send_line(Client& client, const std::string& line);
    static void flush(Client& client);
    void remove_client(int fd);

    Compositor* compositor_;
    int listen_fd_ = -1;
    wl_event_source* listen_source_ = nullptr;
    std::string socket_path_;
    std::vector<std::unique_ptr<Client>> clients_;
};

}  // namespace silenwm
