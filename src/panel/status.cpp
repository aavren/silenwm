#include "silenwm/panel/status.hpp"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>
#include <cmath>

namespace silenwm {
namespace {

const auto manager = QStringLiteral("org.freedesktop.NetworkManager");
const auto managerPath = QStringLiteral("/org/freedesktop/NetworkManager");
const auto properties = QStringLiteral("org.freedesktop.DBus.Properties");
const auto upower = QStringLiteral("org.freedesktop.UPower");
const auto batteryPath = QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice");
const auto batteryInterface = QStringLiteral("org.freedesktop.UPower.Device");

}  // namespace

PanelStatus::PanelStatus(QObject* parent)
    : QObject(parent),
      networkService_(manager, QDBusConnection::systemBus(), QDBusServiceWatcher::WatchForOwnerChange),
      batteryService_(upower, QDBusConnection::systemBus(), QDBusServiceWatcher::WatchForOwnerChange),
      pactl_(QStandardPaths::findExecutable(QStringLiteral("pactl"))) {
    connect(&networkService_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString&, const QString&, const QString& owner) {
        ++networkGeneration_;
        setNetwork(0);
        if (!owner.isEmpty()) queryNetwork();
    });
    connect(&batteryService_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString&, const QString&, const QString& owner) {
        ++batteryGeneration_;
        batteryProperties_.clear();
        updateBattery();
        if (!owner.isEmpty()) queryBattery();
    });

    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    for (auto* process : {&subscription_, &audioQuery_}) {
        process->setProcessEnvironment(env);
        process->setStandardErrorFile(QProcess::nullDevice());
    }

    audioRefresh_.setSingleShot(true);
    audioRefresh_.setInterval(100);
    connect(&audioRefresh_, &QTimer::timeout, this, &PanelStatus::queryAudio);
    audioReconnect_.setSingleShot(true);
    audioReconnect_.setInterval(8000);
    connect(&audioReconnect_, &QTimer::timeout, this, &PanelStatus::startSubscribe);
    connect(&subscription_, &QProcess::readyReadStandardOutput, this, [this] {
        while (subscription_.canReadLine()) {
            const auto line = subscription_.readLine();
            if (line.contains("on sink #") || line.contains("on source #") ||
                line.contains("on card #") || line.contains("on server #")) {
                audioDirty_ = true;
                audioRefresh_.start();
            }
        }
    });
    const auto unavailable = [this] {
        audio_.reset();
        audioDirty_ = true;
        emit changed();
        emit audioDevicesChanged();
        audioReconnect_.start();
    };
    connect(&subscription_, &QProcess::finished, this, unavailable);
    connect(&subscription_, &QProcess::errorOccurred, this, [unavailable](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) unavailable();
    });
    audioTimeout_.setSingleShot(true);
    audioTimeout_.setInterval(5000);
    connect(&audioTimeout_, &QTimer::timeout, &audioQuery_, &QProcess::kill);
    const auto finish = [this](bool ok) {
        audioTimeout_.stop();
        const auto bytes = audioQuery_.readAllStandardOutput();
        if (ok && audioQuery_.arguments().last() == "get-default-sink") {
            defaultSink_ = QString::fromUtf8(bytes).trimmed();
            if (!defaultSink_.isEmpty() && !audioDirty_) {
                audioQuery_.start(pactl_, {"--format=json", "list", "sinks"});
                audioTimeout_.start();
                return;
            }
        }
        if (audioDirty_) {
            if (!audioRefresh_.isActive()) audioRefresh_.start();
            return;
        }
        std::optional<AudioLevel> next;
        if (ok && audioQuery_.arguments().last() == "sinks") {
            const auto sinks = QJsonDocument::fromJson(bytes).array();
            for (const auto& entry : sinks) {
                const auto sink = entry.toObject();
                if (sink.value("name").toString() == defaultSink_) {
                    next = audioLevel(sink);
                    break;
                }
            }
        }
        if (next != audio_) {
            audio_ = next;
            emit changed();
        }
        emit audioDevicesChanged();
    };
    connect(&audioQuery_, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus exit) {
        finish(code == 0 && exit == QProcess::NormalExit);
    });
    connect(&audioQuery_, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(false);
    });
}

PanelStatus::~PanelStatus() {
    for (auto* process : {&subscription_, &audioQuery_}) {
        disconnect(process, nullptr, this, nullptr);
        if (process->state() != QProcess::NotRunning) {
            process->kill();
            process->waitForFinished(200);
        }
    }
}

void PanelStatus::start() {
    auto bus = QDBusConnection::systemBus();
    if (bus.isConnected()) {
        bus.connect(manager, managerPath, properties, QStringLiteral("PropertiesChanged"),
                    this, SLOT(networkProperties(QString,QVariantMap,QStringList)));
        bus.connect(upower, batteryPath, properties, QStringLiteral("PropertiesChanged"),
                    this, SLOT(batteryProperties(QString,QVariantMap,QStringList)));
        queryNetwork();
        queryBattery();
    }
    startSubscribe();
}

void PanelStatus::queryNetwork() {
    auto message = QDBusMessage::createMethodCall(manager, managerPath, properties, QStringLiteral("Get"));
    message << manager << QStringLiteral("State");
    const auto generation = networkGeneration_;
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, generation](auto* result) {
        const QDBusPendingReply<QDBusVariant> reply = *result;
        if (generation == networkGeneration_ && !reply.isError()) setNetwork(reply.value().variant().toUInt());
        result->deleteLater();
    });
}

void PanelStatus::networkProperties(const QString& interface, const QVariantMap& changed,
                                    const QStringList& invalidated) {
    if (interface != manager) return;
    if (const auto it = changed.constFind(QStringLiteral("State")); it != changed.constEnd()) {
        ++networkGeneration_;
        setNetwork(it.value().toUInt());
    } else if (invalidated.contains(QStringLiteral("State"))) {
        ++networkGeneration_;
        queryNetwork();
    }
}

void PanelStatus::setNetwork(uint state) {
    networkOnline_ = state >= 50;
    QString text;
    if (state >= 70) text = QStringLiteral("Internet connected");
    else if (state >= 50) text = QStringLiteral("Network connected, limited internet access");
    else if (state == 40) text = QStringLiteral("Connecting to the network");
    else if (state != 0) text = QStringLiteral("Network disconnected");
    if (text == network_) return;
    network_ = std::move(text);
    emit changed();
}

void PanelStatus::queryBattery() {
    auto message = QDBusMessage::createMethodCall(upower, batteryPath, properties, QStringLiteral("GetAll"));
    message << batteryInterface;
    const auto generation = ++batteryGeneration_;
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, generation](auto* result) {
        const QDBusPendingReply<QVariantMap> reply = *result;
        if (generation == batteryGeneration_ && !reply.isError()) {
            batteryProperties_ = reply.value();
            updateBattery();
        }
        result->deleteLater();
    });
}

void PanelStatus::batteryProperties(const QString& interface, const QVariantMap& changed,
                                   const QStringList& invalidated) {
    if (interface != batteryInterface) return;
    if (batteryProperties_.isEmpty() || !invalidated.isEmpty()) {
        queryBattery();
        return;
    }
    ++batteryGeneration_;
    for (auto it = changed.begin(); it != changed.end(); ++it) batteryProperties_.insert(it.key(), it.value());
    updateBattery();
}

void PanelStatus::updateBattery() {
    std::optional<Battery> next;
    bool valid = false;
    const auto percent = batteryProperties_.value(QStringLiteral("Percentage")).toDouble(&valid);
    if (batteryProperties_.value(QStringLiteral("IsPresent")).toBool() &&
        batteryProperties_.value(QStringLiteral("Type")).toUInt() == 2 &&
        valid && percent >= 0. && percent <= 100.) {
        next = Battery{static_cast<int>(std::lround(percent)),
                       batteryProperties_.value(QStringLiteral("State")).toUInt() == 1};
    }
    if (next == battery_) return;
    battery_ = next;
    emit changed();
}

void PanelStatus::startSubscribe() {
    if (pactl_.isEmpty() || subscription_.state() != QProcess::NotRunning) return;
    subscription_.start(pactl_, {QStringLiteral("subscribe")});
    queryAudio();
}

void PanelStatus::queryAudio() {
    if (pactl_.isEmpty() || audioQuery_.state() != QProcess::NotRunning) return;
    audioDirty_ = false;
    audioQuery_.start(pactl_, {"get-default-sink"});
    audioTimeout_.start();
}

}  // namespace silenwm
