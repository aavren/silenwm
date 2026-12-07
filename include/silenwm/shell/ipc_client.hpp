#pragma once

#include <QJsonObject>
#include <QLocalSocket>
#include <QTimer>

#include <functional>

namespace silenwm {

class IpcClient {
public:
    using StateCallback = std::function<void(const QJsonObject&)>;
    using ReplyCallback = std::function<void(const QJsonObject&)>;

    IpcClient(QString path, StateCallback state, ReplyCallback reply = {});
    ~IpcClient();
    void start();
    bool send(const QJsonObject& request);

private:
    void connectToCompositor();
    void readMessages();

    QString path_;
    StateCallback state_;
    ReplyCallback reply_;
    QLocalSocket socket_;
    QTimer retry_;
};

}  // namespace silenwm
