#include "silenwm/shell/ipc_client.hpp"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonDocument>

#include <sys/stat.h>

namespace silenwm {

IpcClient::IpcClient(QString path, StateCallback state, ReplyCallback reply)
    : path_(std::move(path)), state_(std::move(state)), reply_(std::move(reply)) {
    retry_.setSingleShot(true);
    retry_.setInterval(2000);
    QObject::connect(&retry_, &QTimer::timeout, &retry_, [this] { connectToCompositor(); });
    QObject::connect(&socket_, &QLocalSocket::readyRead, &socket_, [this] { readMessages(); });
    QObject::connect(&socket_, &QLocalSocket::disconnected, &socket_, [this] {
        state_({});
        retry_.start();
    });
    QObject::connect(&socket_, &QLocalSocket::errorOccurred, &socket_, [this] {
        retry_.start();
    });
    socket_.setReadBufferSize(1024 * 1024 + 1);
}

IpcClient::~IpcClient() {
    QObject::disconnect(&socket_, nullptr, &socket_, nullptr);
}

void IpcClient::start() {
    connectToCompositor();
}

void IpcClient::connectToCompositor() {
    if (socket_.state() != QLocalSocket::UnconnectedState) return;
    auto endpoint = path_;
    if (endpoint.isEmpty()) endpoint = qEnvironmentVariable("SILENWM_SOCKET");
    if (endpoint.isEmpty()) {
        const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
        if (!runtime.isEmpty()) {
            const QDir dir(runtime);
            for (const auto& file : dir.entryList({QStringLiteral("silenwm-ipc-*.sock")},
                                                QDir::System | QDir::NoSymLinks)) {
                const auto candidate = dir.filePath(file);
                struct stat metadata{};
                if (lstat(QFile::encodeName(candidate).constData(), &metadata) != 0 ||
                    !S_ISSOCK(metadata.st_mode)) continue;
                if (!endpoint.isEmpty()) {
                    endpoint.clear();
                    break;
                }
                endpoint = candidate;
            }
        }
    }
    if (!endpoint.isEmpty()) socket_.connectToServer(endpoint);
    else retry_.start();
}

void IpcClient::readMessages() {
    QJsonObject latest;
    while (socket_.canReadLine()) {
        const auto document = QJsonDocument::fromJson(socket_.readLine());
        if (!document.isObject()) continue;
        const auto message = document.object();
        if (message.value(QStringLiteral("type")).toString() == QStringLiteral("state")) {
            latest = message;
        } else if (message.contains(QStringLiteral("ok"))) {
            if (!latest.isEmpty()) {
                state_(latest);
                latest = {};
            }
            if (reply_) reply_(message);
            else if (!message.value(QStringLiteral("ok")).toBool())
                qWarning() << "SilenWM IPC:" << message.value(QStringLiteral("error")).toString();
        }
    }
    if (socket_.bytesAvailable() > 1024 * 1024) socket_.abort();
    else if (!latest.isEmpty()) state_(latest);
}

bool IpcClient::send(const QJsonObject& request) {
    if (socket_.state() != QLocalSocket::ConnectedState) return false;
    const auto data = QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
    return socket_.write(data) == data.size();
}

}  // namespace silenwm
