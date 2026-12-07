#include "service_pages.hpp"
#include "silenwm/shell/network.hpp"
#include "silenwm/shell/audio.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QProcess>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

namespace silenwm {
namespace {

using Result = std::function<void(bool, QByteArray)>;

void run(QObject* context, const QString& program, const QStringList& arguments, Result callback) {
    auto* process = new QProcess(context);
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL", "C");
    process->setProcessEnvironment(env);
    QObject::connect(process, &QProcess::errorOccurred, process, [process, callback](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        callback(false, {});
        process->deleteLater();
    });
    QObject::connect(process, &QProcess::finished, process, [process, callback](int code, QProcess::ExitStatus exit) {
        callback(code == 0 && exit == QProcess::NormalExit, process->readAllStandardOutput());
        process->deleteLater();
    });
    QTimer::singleShot(20000, process, [process] {
        if (process->state() != QProcess::NotRunning) process->kill();
    });
    process->start(program, arguments);
}

bool readOnly() { return qEnvironmentVariable("SILENWM_NESTED") != "0"; }

class NetworkPage : public QWidget {
public:
    explicit NetworkPage(QWidget* parent) : QWidget(parent) {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* header = new QHBoxLayout;
        wifi_ = new QCheckBox("Wi-Fi enabled", this);
        wifi_->setEnabled(false);
        auto* refresh = new QPushButton("Refresh", this);
        header->addWidget(wifi_);
        header->addStretch();
        header->addWidget(refresh);
        layout->addLayout(header);
        state_ = new QLabel(this);
        state_->setTextFormat(Qt::PlainText);
        state_->setWordWrap(true);
        layout->addWidget(state_);
        interfaces_ = new QComboBox(this);
        auto* disconnect = new QPushButton("Disconnect", this);
        auto* devices = new QHBoxLayout;
        devices->addWidget(interfaces_, 1);
        devices->addWidget(disconnect);
        layout->addWidget(new QLabel("Interfaces", this));
        layout->addLayout(devices);
        address_ = new QLabel(this);
        address_->setTextFormat(Qt::PlainText);
        address_->setWordWrap(true);
        layout->addWidget(address_);
        connect(interfaces_, &QComboBox::activated, this, [this] { connectionInfo(); });
        list_ = new QListWidget(this);
        list_->setMinimumHeight(190);
        layout->addWidget(new QLabel("Wireless networks", this));
        layout->addWidget(list_);
        auto* connectSaved = new QPushButton("Connect", this);
        auto* connectPassword = new QPushButton("Connect with password", this);
        auto* actions = new QHBoxLayout;
        actions->addWidget(connectSaved);
        actions->addWidget(connectPassword);
        actions->addStretch();
        layout->addLayout(actions);
        const bool available = !program_.isEmpty();
        refresh->setEnabled(available);
        for (auto* button : {disconnect, connectSaved, connectPassword}) button->setEnabled(available && !readOnly());
        if (!available) state_->setText("NetworkManager command line tools are unavailable.");
        else {
            refreshData(true);
            refreshTimer_.setSingleShot(true);
            refreshTimer_.setInterval(500);
            connect(&refreshTimer_, &QTimer::timeout, this, [this] { refreshData(false); });
            connect(&monitor_, &QProcess::readyReadStandardOutput, this, [this] {
                if (!monitor_.readAllStandardOutput().isEmpty()) refreshTimer_.start();
            });
            monitor_.start(program_, {"monitor"});
        }
        connect(refresh, &QPushButton::clicked, this, [this] { refreshData(true); });
        connect(disconnect, &QPushButton::clicked, this, [this] {
            const auto device = interfaces_->currentData().toString();
            if (!device.isEmpty()) mutate({"--wait", "10", "device", "disconnect", device});
        });
        connect(wifi_, &QCheckBox::toggled, this, [this](bool on) { mutate({"radio", "wifi", on ? "on" : "off"}); });
        connect(connectSaved, &QPushButton::clicked, this, [this] {
            const auto selected = list_->currentRow();
            if (selected < 0 || selected >= points_.size()) return;
            const auto& point = points_.at(selected);
            mutate({"--wait", "15", "device", "wifi", "connect", point.bssid, "ifname", point.device, "private", "yes"});
        });
        connect(connectPassword, &QPushButton::clicked, this, [this] {
            const auto selected = list_->currentRow();
            if (selected < 0 || selected >= points_.size() || readOnly()) return;
            const auto point = points_.at(selected);
            if (point.keyManagement.isEmpty()) {
                state_->setText("Password entry supports WPA Personal networks.");
                return;
            }
            bool ok = false;
            auto password = QInputDialog::getText(this, "Wireless password", point.name, QLineEdit::Password, {}, &ok);
            if (!ok || password.isEmpty()) return;
            activateWireless(this, point, std::move(password), [this](QString error, QString) {
                if (error.isEmpty()) refreshData();
                else state_->setText(error);
            });
        });
    }

private:
    void mutate(const QStringList& arguments) {
        if (readOnly() || program_.isEmpty()) return;
        run(this, program_, arguments, [this](bool ok, const QByteArray&) {
            if (ok) refreshData();
            else state_->setText("NetworkManager could not complete the request. Check the connection and permissions.");
        });
    }

    void connectionInfo() {
        const auto device = interfaces_->currentData().toString();
        address_->clear();
        if (device.isEmpty()) return;
        run(this, program_, nmFields("IP4.ADDRESS,IP4.GATEWAY,IP6.ADDRESS", {"device", "show", device}),
            [this, device](bool ok, const QByteArray& response) {
                if (ok && device == interfaces_->currentData().toString()) address_->setText(QString::fromUtf8(response).trimmed());
            });
    }

    void refreshData(bool rescan = false) {
        const auto revision = ++revision_;
        run(this, program_, nmFields("STATE,WIFI", {"general", "status"}),
            [this, revision](bool ok, const QByteArray& response) {
                if (revision != revision_) return;
                const auto data = nmSplit(QString::fromUtf8(response).trimmed());
                const QSignalBlocker blocker(wifi_);
                wifi_->setEnabled(ok && data.size() == 2 && !readOnly());
                wifi_->setChecked(data.value(1) == "enabled");
                state_->setText(ok ? data.value(0) + (readOnly() ? " · Read-only in nested sessions" : QString{})
                                   : "NetworkManager is unavailable.");
            });
        run(this, program_, nmFields("DEVICE,TYPE,STATE,CONNECTION", {"device", "status"}),
            [this, revision](bool ok, const QByteArray& response) {
                if (revision != revision_) return;
                const auto previous = interfaces_->currentData();
                interfaces_->clear();
                if (!ok) return;
                for (const auto& line : QString::fromUtf8(response).split('\n', Qt::SkipEmptyParts)) {
                    const auto data = nmSplit(line);
                    if (data.size() != 4) continue;
                    interfaces_->addItem(data.join(" · "), data.first());
                }
                if (interfaces_->findData(previous) >= 0) interfaces_->setCurrentIndex(interfaces_->findData(previous));
                connectionInfo();
            });
        run(this, program_, nmFields("IN-USE,SSID,SIGNAL,SECURITY,BSSID,SSID-HEX,DEVICE,DBUS-PATH",
            {"device", "wifi", "list", "--rescan", readOnly() || !rescan ? "no" : "auto"}),
            [this, revision](bool ok, const QByteArray& response) {
                if (revision != revision_) return;
                list_->clear();
                points_.clear();
                if (!ok) return;
                for (const auto& line : QString::fromUtf8(response).split('\n', Qt::SkipEmptyParts)) {
                    const auto data = nmSplit(line);
                    if (data.size() != 8 || data[1].isEmpty()) continue;
                    list_->addItem(data[1] + " · " + data[2] + "% · " + (data[0] == "*" ? "Connected" : data[3]));
                    points_.append({data[1], QByteArray::fromHex(data[5].toLatin1()), data[4], data[6],
                                    data[7], wifiKeyManagement(data[3])});
                }
            });
    }

    const QString program_ = QStandardPaths::findExecutable("nmcli");
    QCheckBox* wifi_;
    QLabel* state_;
    QLabel* address_;
    QProcess monitor_;
    QTimer refreshTimer_;
    QComboBox* interfaces_;
    QListWidget* list_;
    QList<WirelessPoint> points_;
    unsigned revision_ = 0;
};

class AudioPage : public QWidget {
public:
    explicit AudioPage(QWidget* parent) : QWidget(parent) {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        status_ = new QLabel(this);
        status_->setWordWrap(true);
        layout->addWidget(status_);
        const auto add = [this, layout](Device& device, QString label, QString type) {
            device.type = std::move(type);
            layout->addWidget(new QLabel(label, this));
            device.choice = new QComboBox(this);
            layout->addWidget(device.choice);
            auto* row = new QHBoxLayout;
            device.volume = new QSpinBox(this);
            device.volume->setRange(0, 150);
            device.volume->setSuffix("%");
            device.volume->setKeyboardTracking(false);
            device.mute = new QCheckBox("Muted", this);
            row->addWidget(new QLabel("Volume", this));
            row->addWidget(device.volume);
            row->addWidget(device.mute);
            row->addStretch();
            layout->addLayout(row);
            QObject::connect(device.choice, &QComboBox::activated, this, [this, &device] {
                const auto name = device.choice->currentData().toString();
                if (!name.isEmpty()) mutate({"set-default-" + device.type, name});
            });
            QObject::connect(device.volume, &QSpinBox::valueChanged, this, [this, &device](int value) {
                const auto name = device.choice->currentData().toString();
                if (!name.isEmpty()) mutate({"set-" + device.type + "-volume", name, QString::number(value) + '%'});
            });
            QObject::connect(device.mute, &QCheckBox::toggled, this, [this, &device](bool mute) {
                const auto name = device.choice->currentData().toString();
                if (!name.isEmpty()) mutate({"set-" + device.type + "-mute", name, mute ? "1" : "0"});
            });
        };
        add(output_, "Output device", "sink");
        add(input_, "Input device", "source");
        cards_ = new QComboBox(this);
        profiles_ = new QComboBox(this);
        layout->addWidget(new QLabel("Audio card and profile", this));
        layout->addWidget(cards_);
        layout->addWidget(profiles_);
        connect(cards_, &QComboBox::activated, this, [this] { updateProfiles(); });
        connect(profiles_, &QComboBox::activated, this, [this] {
            const auto card = cards_->currentData().toString();
            const auto profile = profiles_->currentData().toString();
            if (!card.isEmpty() && !profile.isEmpty()) mutate({"set-card-profile", card, profile});
        });
        streams_ = new QComboBox(this);
        streamVolume_ = new QSpinBox(this);
        streamVolume_->setRange(0, 150);
        streamVolume_->setSuffix("%");
        streamVolume_->setKeyboardTracking(false);
        layout->addWidget(new QLabel("Application playback", this));
        layout->addWidget(streams_);
        layout->addWidget(streamVolume_);
        connect(streams_, &QComboBox::activated, this, [this] { updateStreamVolume(); });
        connect(streamVolume_, &QSpinBox::valueChanged, this, [this](int value) {
            const auto stream = streams_->currentData().toString();
            if (!stream.isEmpty()) mutate({"set-sink-input-volume", stream, QString::number(value) + '%'});
        });
        cards_->setEnabled(false);
        profiles_->setEnabled(false);
        streams_->setEnabled(false);
        streamVolume_->setEnabled(false);
        auto* refresh = new QPushButton("Refresh devices", this);
        layout->addWidget(refresh, 0, Qt::AlignLeft);
        refresh->setEnabled(!program_.isEmpty());
        connect(refresh, &QPushButton::clicked, this, [this] { refreshData(); });
        timer_.setInterval(160);
        timer_.setSingleShot(true);
        connect(&timer_, &QTimer::timeout, this, [this] { refreshData(); });
        connect(&subscribe_, &QProcess::readyReadStandardOutput, this, [this] {
            if (!subscribe_.readAllStandardOutput().isEmpty()) timer_.start();
        });
        if (!program_.isEmpty()) subscribe_.start(program_, {"subscribe"});
        refreshData();
    }

private:
    struct Device { QString type; QComboBox* choice; QSpinBox* volume; QCheckBox* mute; };

    void refreshData() {
        setActive(output_, false);
        setActive(input_, false);
        if (program_.isEmpty()) { status_->setText("PulseAudio-compatible tools are unavailable."); return; }
        const auto revision = ++revision_;
        run(this, program_, {"--format=json", "info"}, [this, revision](bool ok, const QByteArray& bytes) {
            if (revision != revision_) return;
            if (!ok) { status_->setText("The audio server did not respond."); return; }
            const auto info = QJsonDocument::fromJson(bytes).object();
            status_->setText(readOnly() ? "Read-only in nested sessions" : QString{});
            query(output_, info.value("default_sink_name").toString(), revision);
            query(input_, info.value("default_source_name").toString(), revision);
            run(this, program_, {"--format=json", "list", "cards"}, [this, revision](bool ok, const QByteArray& bytes) {
                if (revision != revision_) return;
                const auto previous = cards_->currentData();
                cardData_ = ok ? QJsonDocument::fromJson(bytes).array() : QJsonArray{};
                cards_->clear();
                for (const auto& entry : cardData_) {
                    const auto data = entry.toObject();
                    const auto name = data.value("name").toString();
                    cards_->addItem(data.value("properties").toObject().value("device.description").toString(name), name);
                }
                if (cards_->findData(previous) >= 0) cards_->setCurrentIndex(cards_->findData(previous));
                cards_->setEnabled(cards_->count() > 0);
                updateProfiles();
            });
            run(this, program_, {"--format=json", "list", "sink-inputs"}, [this, revision](bool ok, const QByteArray& bytes) {
                if (revision != revision_) return;
                const auto previous = streams_->currentData();
                streamData_ = ok ? QJsonDocument::fromJson(bytes).array() : QJsonArray{};
                streams_->clear();
                for (const auto& entry : streamData_) {
                    const auto data = entry.toObject();
                    const auto index = QString::number(data.value("index").toInt());
                    const auto props = data.value("properties").toObject();
                    streams_->addItem(props.value("application.name").toString(props.value("media.name").toString(index)), index);
                }
                if (streams_->findData(previous) >= 0) streams_->setCurrentIndex(streams_->findData(previous));
                streams_->setEnabled(streams_->count() > 0);
                updateStreamVolume();
            });
        });
    }

    void updateProfiles() {
        const QSignalBlocker blocker(profiles_);
        const auto card = cardData_.at(cards_->currentIndex()).toObject();
        profiles_->clear();
        const auto active = card.value("active_profile").toString();
        const auto append = [this](const QString& name, const QJsonObject& data) {
            if (name.isEmpty() || data.value("available").toString() == "no") return;
            profiles_->addItem(data.value("description").toString(name), name);
        };
        const auto available = card.value("profiles");
        if (available.isObject()) {
            const auto object = available.toObject();
            for (auto it = object.begin(); it != object.end(); ++it) append(it.key(), it.value().toObject());
        } else {
            for (const auto& item : available.toArray()) {
                const auto data = item.toObject();
                append(data.value("name").toString(), data);
            }
        }
        profiles_->setCurrentIndex(profiles_->findData(active));
        profiles_->setEnabled(profiles_->count() > 0 && !readOnly());
    }

    void updateStreamVolume() {
        const QSignalBlocker blocker(streamVolume_);
        const auto data = streamData_.at(streams_->currentIndex()).toObject();
        const auto volume = audioVolume(data);
        if (volume) streamVolume_->setValue(*volume);
        streamVolume_->setEnabled(volume.has_value() && !readOnly());
    }

    void setActive(Device& device, bool active) {
        const bool editable = active && !readOnly();
        device.choice->setEnabled(editable);
        device.volume->setEnabled(editable);
        device.mute->setEnabled(editable);
    }

    void query(Device& device, const QString& current, unsigned revision) {
        run(this, program_, {"--format=json", "list", device.type + 's'},
            [this, &device, current, revision](bool ok, const QByteArray& bytes) {
                if (revision_ != revision) return;
                const QSignalBlocker a(device.choice), b(device.volume), c(device.mute);
                device.choice->clear();
                setActive(device, false);
                if (!ok) return;
                std::optional<AudioLevel> level;
                for (const auto& item : QJsonDocument::fromJson(bytes).array()) {
                    const auto data = item.toObject();
                    const auto name = data.value("name").toString();
                    if (name.isEmpty()) continue;
                    device.choice->addItem(data.value("description").toString(name), name);
                    if (name != current) continue;
                    level = audioLevel(data);
                }
                device.choice->setCurrentIndex(device.choice->findData(current));
                setActive(device, device.choice->count() > 0);
                if (level) {
                    device.volume->setValue(level->percent);
                    device.mute->setChecked(level->muted);
                } else {
                    device.volume->clear();
                    device.mute->setChecked(false);
                    device.volume->setEnabled(false);
                    device.mute->setEnabled(false);
                }
            });
    }

    void mutate(const QStringList& arguments) {
        if (readOnly()) return;
        run(this, program_, arguments, [this](bool ok, const QByteArray&) {
            if (ok) timer_.start();
            else status_->setText("The audio server rejected the request.");
        });
    }

    const QString program_ = QStandardPaths::findExecutable("pactl");
    QProcess subscribe_;
    QTimer timer_;
    QLabel* status_;
    QComboBox *cards_, *profiles_, *streams_;
    QSpinBox* streamVolume_;
    QJsonArray cardData_, streamData_;
    Device output_, input_;
    unsigned revision_ = 0;
};

} // namespace

QWidget* networkSettings(QWidget* parent) { return new NetworkPage(parent); }
QWidget* audioSettings(QWidget* parent) { return new AudioPage(parent); }

} // namespace silenwm
