#include "silenwm/panel/status.hpp"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QRegularExpression>
#include <QStandardPaths>
#include <cmath>

namespace silenwm {
namespace {

const auto manager = QStringLiteral("org.freedesktop.NetworkManager");
const auto managerPath = QStringLiteral("/org/freedesktop/NetworkManager");
const auto properties = QStringLiteral("org.freedesktop.DBus.Properties");
const auto defaultSink = QStringLiteral("@DEFAULT_SINK@");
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
    for (auto* process : {&subscription_, &volume_, &mute_}) {
        process->setProcessEnvironment(env);
        process->setStandardErrorFile(QProcess::nullDevice());
    }

    audioRefresh_.setSingleShot(true);
    audioRefresh_.setInterval(100);
    connect(&audioRefresh_, &QTimer::timeout, this, [this] {
        queryAudio();
        emit audioDevicesChanged();
    });
    audioReconnect_.setSingleShot(true);
    audioReconnect_.setInterval(8000);
    connect(&audioReconnect_, &QTimer::timeout, this, &PanelStatus::startSubscribe);
    connect(&subscription_, &QProcess::readyReadStandardOutput, this, [this] {
        while (subscription_.canReadLine()) {
            const auto line = subscription_.readLine();
            if (line.contains("on sink #") || line.contains("on source #") ||
                line.contains("on card #") || line.contains("on server #")) audioRefresh_.start();
        }
    });
    const auto unavailable = [this] {
        volumePercent_.reset();
        muted_.reset();
        emit changed();
        audioReconnect_.start();
    };
    connect(&subscription_, &QProcess::finished, this, unavailable);
    connect(&subscription_, &QProcess::errorOccurred, this, [unavailable](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) unavailable();
    });
    connect(&volume_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
        volumePercent_.reset();
        const auto text = QString::fromUtf8(volume_.readAllStandardOutput());
        if (code == 0 && exit == QProcess::NormalExit) {
            static const QRegularExpression percent(QStringLiteral("(\\d+)%"));
            auto matches = percent.globalMatch(text);
            int total = 0;
            int channels = 0;
            while (matches.hasNext()) {
                total += matches.next().captured(1).toInt();
                ++channels;
            }
            if (channels > 0) volumePercent_ = total / channels;
        }
        emit changed();
    });
    connect(&mute_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
        muted_.reset();
        const auto value = mute_.readAllStandardOutput().trimmed();
        if (code == 0 && exit == QProcess::NormalExit && (value == "Mute: yes" || value == "Mute: no")) {
            muted_ = value == "Mute: yes";
        }
        emit changed();
    });
}

PanelStatus::~PanelStatus() {
    for (auto* process : {&subscription_, &volume_, &mute_}) {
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

std::optional<PanelStatus::Audio> PanelStatus::audio() const {
    if (volumePercent_ && muted_) return Audio{*volumePercent_, *muted_};
    return std::nullopt;
}

void PanelStatus::startSubscribe() {
    if (pactl_.isEmpty() || subscription_.state() != QProcess::NotRunning) return;
    subscription_.start(pactl_, {QStringLiteral("subscribe")});
    queryAudio();
}

void PanelStatus::queryAudio() {
    if (pactl_.isEmpty()) return;
    if (volume_.state() == QProcess::NotRunning) volume_.start(pactl_, {QStringLiteral("get-sink-volume"), defaultSink});
    if (mute_.state() == QProcess::NotRunning) mute_.start(pactl_, {QStringLiteral("get-sink-mute"), defaultSink});
}

}  // namespace silenwm
