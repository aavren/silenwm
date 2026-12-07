#include "silenwm/panel/system_menus.hpp"

#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QDBusObjectPath>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>

#include <algorithm>
#include <array>

#include "silenwm/shell/network.hpp"

namespace silenwm {
namespace {

const auto networkManager = QStringLiteral("org.freedesktop.NetworkManager");
const auto networkPath = QStringLiteral("/org/freedesktop/NetworkManager");
const auto login = QStringLiteral("org.freedesktop.login1");
const auto loginPath = QStringLiteral("/org/freedesktop/login1");
const auto loginInterface = login + QStringLiteral(".Manager");

const std::array powerActions{
    std::pair{QStringLiteral("Suspend"), QStringLiteral("Suspend")},
    std::pair{QStringLiteral("Reboot"), QStringLiteral("Restart")},
    std::pair{QStringLiteral("PowerOff"), QStringLiteral("Shut down")}
};

QStringList lines(const QString& text) {
    return text.split(u'\n', Qt::SkipEmptyParts);
}

int volume(const QJsonObject& device) {
    const auto channels = device.value(QStringLiteral("volume")).toObject();
    int total = 0, count = 0;
    for (const auto& channel : channels) {
        auto percentage = channel.toObject().value(QStringLiteral("value_percent")).toString();
        if (!percentage.endsWith(u'%')) continue;
        percentage.chop(1);
        bool valid;
        const int value = percentage.toInt(&valid);
        if (valid) { total += value; ++count; }
    }
    return count ? total / count : -1;
}

} // namespace

SystemMenus::SystemMenus(const ShellTheme& theme, PanelStatus& status, IpcClient& ipc)
    : menu_(theme), status_(status), ipc_(ipc),
      nmcli_(QStandardPaths::findExecutable(QStringLiteral("nmcli"))),
      pactl_(QStandardPaths::findExecutable(QStringLiteral("pactl"))),
      rfkill_(QStandardPaths::findExecutable(QStringLiteral("rfkill"))),
      nested_(qEnvironmentVariable("SILENWM_NESTED") != QStringLiteral("0")) {
    connect(&status_, &PanelStatus::changed, this, [this] {
        if (menu_.visible() && !confirming_ && !busy_ && kind_ != Kind::Session) render();
    });
    connect(&status_, &PanelStatus::audioDevicesChanged, this, [this] {
        if (menu_.visible() && !busy_ && kind_ == Kind::Audio) {
            ++revision_;
            queryAudio();
        }
    });
}

void SystemMenus::open(Kind kind, QString output, int side) {
    const bool same = menu_.visible() && kind == kind_;
    ++revision_;
    menu_.close();
    if (same) return;
    kind_ = kind;
    busy_ = confirming_ = false;
    error_.clear();
    allowedPower_.clear();
    if (!menu_.open(std::move(output), ShellMetrics::Menu::gap, side, false,
                    {{kind == Kind::Network ? QStringLiteral("Network") :
                      kind == Kind::Audio ? QStringLiteral("Audio") : QStringLiteral("Session")}})) return;
    refresh();
}

void SystemMenus::run(const QString& program, QStringList args, Result result) {
    if (program.isEmpty()) return;
    auto* process = new QProcess(this);
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    process->setProcessEnvironment(env);
    const auto revision = revision_;
    connect(process, &QProcess::errorOccurred, this, [this, process, revision, result](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        if (revision == revision_ && menu_.visible()) result(false, process->errorString().toUtf8());
        process->deleteLater();
    });
    connect(process, &QProcess::finished, this, [this, process, revision, result](int code, QProcess::ExitStatus exit) {
        const bool ok = code == 0 && exit == QProcess::NormalExit;
        const auto text = ok ? process->readAllStandardOutput() : process->readAllStandardError();
        if (revision == revision_ && menu_.visible()) result(ok, text);
        process->deleteLater();
    });
    process->start(program, args, QIODevice::ReadOnly);
    QTimer::singleShot(20000, process, [process] {
        if (process->state() != QProcess::NotRunning) process->kill();
    });
}

void SystemMenus::refresh() {
    render();
    if (kind_ == Kind::Network) queryNetwork();
    else if (kind_ == Kind::Audio) queryAudio();
    else queryPower();
}

void SystemMenus::render() {
    if (confirming_) return;
    Rows rows;
    if (kind_ == Kind::Network) rows = networkRows();
    else if (kind_ == Kind::Audio) rows = audioRows();
    else rows = sessionRows();
    if (!error_.isEmpty()) rows.insert(1, {error_});
    menu_.setRows(std::move(rows));
}

void SystemMenus::mutate(const QString& program, QStringList args) {
    if (nested_ || busy_) return;
    busy_ = true;
    error_.clear();
    ++revision_;
    run(program, std::move(args), [this](bool ok, const QByteArray& response) {
        busy_ = false;
        if (!ok) {
            error_ = QString::fromUtf8(response).simplified();
            if (error_.isEmpty()) error_ = QStringLiteral("The service could not complete the request");
        }
        refresh();
    });
}

void SystemMenus::queryNetwork() {
    const auto read = [this](QString& target, QStringList args, const QString& program) {
        run(program, std::move(args), [this, &target](bool ok, const QByteArray& value) {
            target = ok ? QString::fromUtf8(value) : QString();
            render();
        });
    };
    read(networkRadio_, nmFields(QStringLiteral("WIFI-HW,WIFI"), {"radio"}), nmcli_);
    read(connections_, nmFields(QStringLiteral("NAME,TYPE,DEVICE"), {"connection", "show", "--active"}), nmcli_);
    read(accessPoints_, nmFields(QStringLiteral("IN-USE,SSID,SIGNAL,SECURITY,BSSID,SSID-HEX,DEVICE,DBUS-PATH"),
         {"device", "wifi", "list", "--rescan", nested_ ? "no" : "auto"}), nmcli_);
    if (!nested_ && !rfkill_.isEmpty() && QFileInfo(QStringLiteral("/dev/rfkill")).isWritable())
        read(radios_, {"--noheadings", "--raw", "--output", "SOFT", "list"}, rfkill_);
}

SystemMenus::Rows SystemMenus::networkRows() {
    Rows rows{{QStringLiteral("Network"), status_.network()}};
    const auto radio = nmSplit(networkRadio_.trimmed());
    if (radio.size() == 2 && radio[0] == QStringLiteral("enabled")) {
        const bool on = radio[1] == QStringLiteral("enabled");
        ShellMenu::Row wifi{QStringLiteral("Wi-Fi"), on ? QStringLiteral("On") : QStringLiteral("Off")};
        if (!nested_) wifi.action = [this, on] { mutate(nmcli_, {"radio", "wifi", on ? "off" : "on"}); };
        wifi.closeOnClick = false;
        rows.append(std::move(wifi));
    }
    if (!radios_.isEmpty() && !nested_) {
        const auto states = lines(radios_);
        const bool blocked = std::ranges::all_of(states, [](const auto& state) { return state.trimmed() == "blocked"; });
        rows.append({QStringLiteral("Airplane mode"), blocked ? QStringLiteral("On") : QStringLiteral("Off"),
            [this, blocked] { mutate(rfkill_, {blocked ? "unblock" : "block", "all"}); }, -1, {}, false});
    }
    for (const auto& line : lines(connections_)) {
        const auto connection = nmSplit(line);
        if (connection.size() != 3 || connection[2].isEmpty() || connection[2] == "lo") continue;
        rows.append({connection[0], connection[2]});
        if (!nested_) rows.append({QStringLiteral("Disconnect %1").arg(connection[0]), {},
            [this, device = connection[2]] { mutate(nmcli_, {"--wait", "10", "device", "disconnect", device}); },
            -1, {}, false});
    }
    if (!nmcli_.isEmpty()) rows.append({QStringLiteral("Refresh networks"), {},
        [this] { ++revision_; queryNetwork(); }, -1, {}, false});
    QSet<QString> shown;
    for (const auto& line : lines(accessPoints_)) {
        const auto network = nmSplit(line);
        if (network.size() != 8 || network[1].isEmpty() || shown.contains(network[1])) continue;
        shown.insert(network[1]);
        const auto security = network[3] == "--" ? QString() : network[3];
        const auto detail = QStringLiteral("%1%  %2").arg(network[2],
            network[0] == "*" ? QStringLiteral("Connected") : security).trimmed();
        ShellMenu::Row row{network[1], detail};
        if (!nested_ && network[0] != "*") {
            const auto keyManagement = wifiKeyManagement(security);
            const AccessPoint point{network[1], QByteArray::fromHex(network[5].toLatin1()),
                                    network[4], network[6], network[7], keyManagement};
            row.action = [this, point] { chooseNetwork(point); };
        }
        row.closeOnClick = false;
        rows.append(std::move(row));
    }
    return rows;
}

void SystemMenus::chooseNetwork(const AccessPoint& point) {
    if (nested_ || busy_) return;
    const auto saved = [this, point] {
        confirming_ = false;
        QStringList args{"--wait", "15", "device", "wifi", "connect", point.bssid, "private", "yes"};
        if (!point.device.isEmpty()) args.append({"ifname", point.device});
        mutate(nmcli_, std::move(args));
    };
    if (point.keyManagement.isEmpty() || point.device.isEmpty() || point.ssid.isEmpty() ||
        !point.object.startsWith(QStringLiteral("/org/freedesktop/NetworkManager/AccessPoint/"))) {
        saved();
        return;
    }
    confirming_ = true;
    menu_.setRows({{point.name}, {QStringLiteral("Use saved connection"), {}, saved, -1, {}, false},
        {QStringLiteral("Enter password"), {}, [this, point] {
            menu_.requestPassword(point.name,
                [this, point](QString password) { connectWithPassword(point, std::move(password)); },
                [this, point] { chooseNetwork(point); });
        }, -1, {}, false},
        {QStringLiteral("Cancel"), {}, [this] { confirming_ = false; render(); }, -1, {}, false}});
    menu_.select(1);
}

void SystemMenus::connectWithPassword(const AccessPoint& point, QString password) {
    if (nested_ || busy_) return;
    busy_ = true;
    menu_.setRows({{point.name, QStringLiteral("Connecting")}});
    const auto revision = revision_;
    activateWireless(this, {point.name, point.ssid, point.bssid, point.device, point.object, point.keyManagement},
        std::move(password), [this, revision](QString error, QString connection) {
            if (revision != revision_ || !menu_.visible()) return;
            if (!error.isEmpty()) networkResult(std::move(error));
            else awaitNetwork(std::move(connection), revision, 25);
        });
}

void SystemMenus::awaitNetwork(QString path, unsigned revision, int attempts) {
    if (revision != revision_ || !menu_.visible()) return;
    auto query = QDBusMessage::createMethodCall(networkManager, path, QStringLiteral("org.freedesktop.DBus.Properties"),
                                               QStringLiteral("Get"));
    query << QStringLiteral("org.freedesktop.NetworkManager.Connection.Active") << QStringLiteral("State");
    auto* response = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(query, 2000), this);
    connect(response, &QDBusPendingCallWatcher::finished, this, [this, path, revision, attempts](auto* result) {
        const QDBusPendingReply<QDBusVariant> reply = *result;
        result->deleteLater();
        if (revision != revision_ || !menu_.visible()) return;
        constexpr uint activated = 2, deactivated = 4;
        const auto state = reply.isError() ? deactivated : reply.value().variant().toUInt();
        if (state == activated) networkResult({});
        else if (state == deactivated || attempts <= 1)
            networkResult(QStringLiteral("NetworkManager could not connect"));
        else QTimer::singleShot(1000, this, [this, path, revision, attempts] {
            awaitNetwork(path, revision, attempts - 1);
        });
    });
}

void SystemMenus::networkResult(QString error) {
    busy_ = confirming_ = false;
    error_ = std::move(error);
    refresh();
}

void SystemMenus::queryAudio() {
    const auto devices = [this](QJsonArray& target, const QString& type) {
        run(pactl_, {"--format=json", "list", type}, [this, &target](bool ok, const QByteArray& data) {
            target = ok ? QJsonDocument::fromJson(data).array() : QJsonArray();
            render();
        });
    };
    const auto deviceName = [this](QString& target, const QString& command) {
        run(pactl_, {command}, [this, &target](bool ok, const QByteArray& data) {
            target = ok ? QString::fromUtf8(data).trimmed() : QString();
            render();
        });
    };
    devices(sinks_, QStringLiteral("sinks"));
    devices(sources_, QStringLiteral("sources"));
    deviceName(sink_, QStringLiteral("get-default-sink"));
    deviceName(source_, QStringLiteral("get-default-source"));
}

SystemMenus::Rows SystemMenus::audioRows() {
    Rows rows{{QStringLiteral("Audio"), nested_ ? QStringLiteral("Read-only in nested session") : QString()}};
    const auto appendDevices = [this, &rows](const QJsonArray& devices, const QString& active, bool input) {
        const QString deviceType = input ? QStringLiteral("source") : QStringLiteral("sink");
        for (const auto& value : devices) {
            const auto device = value.toObject();
            const auto name = device.value(QStringLiteral("name")).toString();
            if (name.isEmpty() || (input && name.endsWith(QStringLiteral(".monitor")))) continue;
            const auto label = device.value(QStringLiteral("description")).toString(name);
            const bool current = name == active;
            ShellMenu::Row row{label, current ? QStringLiteral("Default") : QString()};
            if (!nested_ && !current) row.action = [this, deviceType, name] {
                mutate(pactl_, {QStringLiteral("set-default-") + deviceType, name});
            };
            row.closeOnClick = false;
            if (current) {
                const auto percent = volume(device);
                const auto title = input ? QStringLiteral("Microphone volume") : QStringLiteral("Output volume");
                if (percent >= 0) {
                    ShellMenu::Row slider{title, {}, {}, percent};
                    if (!nested_) slider.setLevel = [this, deviceType, name](int level) {
                        mutate(pactl_, {QStringLiteral("set-") + deviceType + QStringLiteral("-volume"),
                                        name, QStringLiteral("%1%").arg(level)});
                    };
                    rows.append(std::move(slider));
                }
                const bool muted = device.value(QStringLiteral("mute")).toBool();
                ShellMenu::Row mute{input ? QStringLiteral("Microphone") : QStringLiteral("Output"),
                                    muted ? QStringLiteral("Muted") : QStringLiteral("Unmuted")};
                if (!nested_) mute.action = [this, deviceType, name] {
                    mutate(pactl_, {QStringLiteral("set-") + deviceType + QStringLiteral("-mute"), name, "toggle"});
                };
                mute.closeOnClick = false;
                rows.append(std::move(mute));
            }
            rows.append(std::move(row));
        }
    };
    appendDevices(sinks_, sink_, false);
    appendDevices(sources_, source_, true);
    if (rows.size() == 1) {
        if (const auto audio = status_.audio())
            rows.append({QStringLiteral("Output volume"), audio->muted ? QStringLiteral("Muted") :
                         QStringLiteral("%1%").arg(audio->percent)});
    }
    return rows;
}

void SystemMenus::queryPower() {
    if (nested_) return;
    const auto revision = revision_;
    for (const auto& [method, label] : powerActions) {
        auto message = QDBusMessage::createMethodCall(login, loginPath, loginInterface, QStringLiteral("Can") + method);
        auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, method, revision](auto* result) {
            const QDBusPendingReply<QString> reply = *result;
            result->deleteLater();
            if (revision != revision_ || reply.isError() || !menu_.visible()) return;
            if (reply.value() == QStringLiteral("yes") || reply.value() == QStringLiteral("challenge")) {
                if (!allowedPower_.contains(method)) allowedPower_.append(method);
                render();
            }
        });
    }
}

SystemMenus::Rows SystemMenus::sessionRows() {
    Rows rows{{QStringLiteral("Session")}};
    rows.append({QStringLiteral("Log out of SilenWM"), {}, [this] {
        confirm(QStringLiteral("Log out of SilenWM?"), [this] {
            ipc_.send({{QStringLiteral("command"), QStringLiteral("quit")}});
        });
    }, -1, {}, false});
    if (nested_) return rows;
    for (const auto& [method, label] : powerActions) {
        if (!allowedPower_.contains(method)) continue;
        rows.append({label, {}, [this, method, label] {
            confirm(label + u'?', [this, method] { power(method); });
        }, -1, {}, false});
    }
    return rows;
}

void SystemMenus::confirm(QString label, std::function<void()> action) {
    confirming_ = true;
    menu_.setRows({{std::move(label)}, {QStringLiteral("Cancel"), {}, [this] {
        confirming_ = false;
        render();
    }, -1, {}, false}, {QStringLiteral("Confirm"), {}, std::move(action), -1, {}, false}});
    menu_.select(1);
}

void SystemMenus::power(const QString& method) {
    if (nested_ || !allowedPower_.contains(method) || busy_) return;
    busy_ = true;
    auto message = QDBusMessage::createMethodCall(login, loginPath, loginInterface, method);
    message.setInteractiveAuthorizationAllowed(true);
    message << true;
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, 60000), this);
    const auto revision = revision_;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, revision](auto* result) {
        const QDBusPendingReply<> reply = *result;
        result->deleteLater();
        if (revision != revision_ || !menu_.visible()) return;
        busy_ = confirming_ = false;
        if (reply.isError()) error_ = reply.error().message();
        render();
    });
}

} // namespace silenwm
