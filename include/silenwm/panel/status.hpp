#pragma once

#include "silenwm/shell/audio.hpp"
#include <QDBusServiceWatcher>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <optional>

namespace silenwm {

class PanelStatus : public QObject {
    Q_OBJECT

public:
    struct Battery {
        int percent;
        bool charging;
        bool operator==(const Battery&) const = default;
    };

    explicit PanelStatus(QObject* parent = nullptr);
    ~PanelStatus() override;

    void start();
    std::optional<AudioLevel> audio() const { return audio_; }
    std::optional<Battery> battery() const { return battery_; }
    QString network() const { return network_; }
    bool networkOnline() const { return networkOnline_; }
signals:
    void changed();
    void audioDevicesChanged();

private slots:
    void networkProperties(const QString& interface, const QVariantMap& changed,
                           const QStringList& invalidated);
    void batteryProperties(const QString& interface, const QVariantMap& changed,
                           const QStringList& invalidated);

private:
    void queryNetwork();
    void setNetwork(uint state);
    void queryBattery();
    void updateBattery();
    void queryAudio();
    void startSubscribe();

    QDBusServiceWatcher networkService_, batteryService_;
    QProcess subscription_, audioQuery_;
    QTimer audioRefresh_, audioReconnect_, audioTimeout_;
    QString defaultSink_;
    QString pactl_;
    QString network_;
    bool networkOnline_ = false;
    std::optional<AudioLevel> audio_;
    bool audioDirty_ = false;
    QVariantMap batteryProperties_;
    std::optional<Battery> battery_;
    unsigned networkGeneration_ = 0;
    unsigned batteryGeneration_ = 0;
};

}  // namespace silenwm
