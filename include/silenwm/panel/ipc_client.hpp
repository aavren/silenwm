#pragma once

#include <QObject>
#include <QJsonObject>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QTimer>
#include <functional>
#include <optional>

namespace silenwm {

class IpcClient : public QObject {
    Q_OBJECT

public:
    explicit IpcClient(QObject* parent = nullptr);
    ~IpcClient() override;

    bool connect(const QString& socket_path = "");
    void disconnect();
    bool connected() const { return connected_; }

    void send_event(const QString& event, const QJsonObject& payload = QJsonObject());

    std::optional<QJsonObject> request(const QString& request, const QJsonObject& payload = QJsonObject(), int timeout_ms = 5000);

    using EventCallback = std::function<void(const QString& event, const QJsonObject& payload)>;
    void on_event(const QString& event, EventCallback callback);

signals:
    void connected();
    void disconnected();
    void event_received(const QString& event, const QJsonObject& payload);

private:
    void on_ready_read();
    void on_connected();
    void on_disconnected();
    void on_error(QLocalSocket::LocalSocketError error);
    void handle_message(const QJsonObject& msg);
    void send_json(const QJsonObject& json);

    QLocalSocket* socket_ = nullptr;
    QString socket_path_;
    bool connected_ = false;
    QByteArray read_buffer_;
    QTimer* reconnect_timer_ = nullptr;

    QHash<QString, QVector<EventCallback>> event_callbacks_;
    QHash<uint32_t, std::function<void(const QJsonObject&)>> pending_requests_;
    uint32_t request_serial_ = 1;
};

}  // namespace silenwm