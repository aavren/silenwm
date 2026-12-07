#include "silenwm/panel/ipc_client.hpp"
#include "silenwm/common/logging.hpp"
#include <QLocalSocket>
#include <QTimer>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QDir>

namespace silenwm {

IpcClient::IpcClient(QObject* parent)
    : QObject(parent) {
    socket_ = new QLocalSocket(this);
    connect(socket_, &QLocalSocket::readyRead, this, &IpcClient::on_ready_read);
    connect(socket_, &QLocalSocket::connected, this, &IpcClient::on_connected);
    connect(socket_, &QLocalSocket::disconnected, this, &IpcClient::on_disconnected);
    connect(socket_, QOverload<QLocalSocket::LocalSocketError>::of(&QLocalSocket::errorOccurred),
            this, &IpcClient::on_error);

    reconnect_timer_ = new QTimer(this);
    reconnect_timer_->setInterval(5000);
    reconnect_timer_->setSingleShot(true);
    connect(reconnect_timer_, &QTimer::timeout, [this]() {
        if (!connected_) connect();
    });
}

IpcClient::~IpcClient() {
    disconnect();
}

bool IpcClient::connect(const QString& socket_path) {
    if (connected_) return true;

    QString path = socket_path;
    if (path.isEmpty()) {
        QString runtime_dir = qEnvironmentVariable("XDG_RUNTIME_DIR");
        if (runtime_dir.isEmpty()) runtime_dir = "/tmp";
        // Find the socket
        QDir dir(runtime_dir);
        QStringList sockets = dir.entryList(QStringList() << "silenwm-ipc-*.sock");
        if (!sockets.isEmpty()) {
            path = runtime_dir + "/" + sockets.first();
        } else {
            path = runtime_dir + "/silenwm-ipc.sock";
        }
    }

    socket_path_ = path;
    socket_->connectToServer(path);

    if (!socket_->waitForConnected(1000)) {
        LOG_WARN("IPC connection failed: {}", socket_->errorString().toStdString());
        reconnect_timer_->start();
        return false;
    }

    return true;
}

void IpcClient::disconnect() {
    if (connected_) {
        socket_->disconnectFromServer();
        connected_ = false;
        emit disconnected();
    }
}

void IpcClient::send_event(const QString& event, const QJsonObject& payload) {
    if (!connected_) return;

    QJsonObject msg;
    msg["event"] = event;
    msg["payload"] = payload;
    msg["serial"] = 0;

    send_json(msg);
}

std::optional<QJsonObject> IpcClient::request(const QString& request, const QJsonObject& payload, int timeout_ms) {
    if (!connected_) return std::nullopt;

    uint32_t serial = request_serial_++;

    QJsonObject msg;
    msg["event"] = request;
    msg["payload"] = payload;
    msg["serial"] = serial;

    // Use a promise-like approach with event loop
    QEventLoop loop;
    std::optional<QJsonObject> result;

    pending_requests_[serial] = [&loop, &result](const QJsonObject& response) {
        result = response;
        loop.quit();
    };

    send_json(msg);

    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(timeout_ms);

    loop.exec();

    pending_requests_.remove(serial);
    return result;
}

void IpcClient::on_event(const QString& event, EventCallback callback) {
    event_callbacks_[event].append(std::move(callback));
}

void IpcClient::on_ready_read() {
    read_buffer_ += socket_->readAll();

    while (true) {
        int newline = read_buffer_.indexOf('\n');
        if (newline < 0) break;

        QByteArray line = read_buffer_.left(newline);
        read_buffer_.remove(0, newline + 1);

        if (line.isEmpty()) continue;

        QJsonParseError error;
        QJsonDocument doc = QJsonDocument::fromJson(line, &error);
        if (error.error != QJsonParseError::NoError) {
            LOG_WARN("IPC parse error: {}", error.errorString().toStdString());
            continue;
        }

        if (doc.isObject()) {
            handle_message(doc.object());
        }
    }
}

void IpcClient::on_connected() {
    connected_ = true;
    LOG_INFO("Panel IPC connected");
    emit connected();
}

void IpcClient::on_disconnected() {
    if (connected_) {
        connected_ = false;
        LOG_WARN("Panel IPC disconnected");
        emit disconnected();
        reconnect_timer_->start();
    }
}

void IpcClient::on_error(QLocalSocket::LocalSocketError error) {
    LOG_ERROR("IPC socket error: {}", socket_->errorString().toStdString());
}

void IpcClient::handle_message(const QJsonObject& msg) {
    QString event = msg["event"].toString();
    QJsonObject payload = msg["payload"].toObject();
    uint32_t serial = msg["serial"].toInt();

    if (serial != 0) {
        // Response to a request
        auto it = pending_requests_.find(serial);
        if (it != pending_requests_.end()) {
            it->second(payload);
            pending_requests_.erase(it);
        }
    } else {
        // Event broadcast
        emit event_received(event, payload);

        auto it = event_callbacks_.find(event);
        if (it != event_callbacks_.end()) {
            for (const auto& callback : it->second) {
                try {
                    callback(event, payload);
                } catch (const std::exception& e) {
                    LOG_ERROR("IPC event callback error: {}", e.what());
                }
            }
        }
    }
}

void IpcClient::send_json(const QJsonObject& json) {
    QJsonDocument doc(json);
    QByteArray data = doc.toJson(QJsonDocument::Compact) + '\n';
    socket_->write(data);
    socket_->flush();
}

}  // namespace silenwm