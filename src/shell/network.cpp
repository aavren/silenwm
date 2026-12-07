#include "silenwm/shell/network.hpp"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QUuid>

using NetworkSettings = QMap<QString, QVariantMap>;
Q_DECLARE_METATYPE(NetworkSettings)

namespace silenwm {
namespace {
const auto service = QStringLiteral("org.freedesktop.NetworkManager");
const auto path = QStringLiteral("/org/freedesktop/NetworkManager");
}

QStringList nmFields(const QString& names, QStringList command) {
    QStringList args{"--terse", "--escape", "yes", "--fields", names};
    args.append(command);
    return args;
}

QStringList nmSplit(const QString& line) {
    QStringList result{QString()};
    bool escaped = false;
    for (const auto ch : line) {
        if (escaped) result.last() += ch;
        else if (ch == u':') result.append(QString());
        else if (ch != u'\\') result.last() += ch;
        escaped = !escaped && ch == u'\\';
    }
    return result;
}

QString wifiKeyManagement(const QString& security) {
    if (security.contains("802.1X")) return {};
    if (security.contains("WPA1") || security.contains("WPA2")) return "wpa-psk";
    if (security.contains("WPA3")) return "sae";
    return {};
}

void activateWireless(QObject* context, const WirelessPoint& point, QString password,
                      std::function<void(QString, QString)> done) {
    if (point.keyManagement.isEmpty() || point.device.isEmpty() || point.ssid.isEmpty() ||
        !point.object.startsWith("/org/freedesktop/NetworkManager/AccessPoint/")) {
        done("NetworkManager did not advertise a supported personal Wi-Fi profile.", {});
        return;
    }
    auto query = QDBusMessage::createMethodCall(service, path, service, "GetDeviceByIpIface");
    query << point.device;
    auto* device = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(query), context);
    QObject::connect(device, &QDBusPendingCallWatcher::finished, context,
        [context, point, password = std::move(password), done = std::move(done)](auto* result) {
            const QDBusPendingReply<QDBusObjectPath> reply = *result;
            result->deleteLater();
            if (reply.isError()) { done("NetworkManager could not find the Wi-Fi interface.", {}); return; }
            NetworkSettings settings{
                {"connection", {{"id", point.name}, {"uuid", QUuid::createUuid().toString(QUuid::WithoutBraces)},
                    {"type", "802-11-wireless"}, {"autoconnect", false}}},
                {"802-11-wireless", {{"ssid", point.ssid}, {"mode", "infrastructure"}}},
                {"802-11-wireless-security", {{"key-mgmt", point.keyManagement}, {"psk", password}}}
            };
            const auto user = qEnvironmentVariable("USER");
            if (!user.isEmpty())
                settings["connection"].insert("permissions", QStringList{"user:" + user + ':'});
            qDBusRegisterMetaType<NetworkSettings>();
            auto message = QDBusMessage::createMethodCall(service, path, service, "AddAndActivateConnection2");
            message.setInteractiveAuthorizationAllowed(true);
            message << QVariant::fromValue(settings) << QVariant::fromValue(reply.value())
                    << QVariant::fromValue(QDBusObjectPath(point.object)) << QVariantMap{{"persist", "volatile"}};
            auto* call = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, 60000), context);
            QObject::connect(call, &QDBusPendingCallWatcher::finished, context, [done = std::move(done)](auto* result) {
                const QDBusPendingReply<QDBusObjectPath, QDBusObjectPath, QVariantMap> reply = *result;
                result->deleteLater();
                if (reply.isError()) done("NetworkManager could not activate the connection.", {});
                else done({}, reply.argumentAt<1>().path());
            });
        });
}

} // namespace silenwm
