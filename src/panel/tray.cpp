#include "silenwm/panel/tray.hpp"
#include "silenwm/shell/applications.hpp"
#include "silenwm/shell/theme.hpp"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QtEndian>

#include <limits>

namespace silenwm {
namespace {

const auto watcherService = QStringLiteral("org.kde.StatusNotifierWatcher");
const auto watcherPath = QStringLiteral("/StatusNotifierWatcher");
const auto itemInterface = QStringLiteral("org.kde.StatusNotifierItem");
const auto itemPath = QStringLiteral("/StatusNotifierItem");
const auto properties = QStringLiteral("org.freedesktop.DBus.Properties");

QString serviceName(const QString& address) {
    return address.section(u'/', 0, 0);
}

QString objectPath(const QString& address) {
    const auto slash = address.indexOf(u'/');
    return slash < 0 ? itemPath : address.mid(slash);
}

QImage pixmap(const QVariant& value) {
    if (!value.canConvert<QDBusArgument>()) return {};
    const auto data = value.value<QDBusArgument>();
    if (data.currentType() != QDBusArgument::ArrayType) return {};
    QImage chosen;
    int score = std::numeric_limits<int>::max();
    data.beginArray();
    while (!data.atEnd()) {
        int width = 0, height = 0;
        QByteArray bytes;
        data.beginStructure();
        data >> width >> height >> bytes;
        data.endStructure();
        if (width <= 0 || height <= 0 || width > 512 || height > 512 || bytes.size() != width * height * 4)
            continue;
        const int difference = std::abs(std::max(width, height) - 2 * ShellMetrics::icon);
        if (difference >= score) continue;
        score = difference;
        chosen = QImage(width, height, QImage::Format_ARGB32);
        if (chosen.isNull()) continue;
        const auto* raw = reinterpret_cast<const uchar*>(bytes.constData());
        for (int y = 0; y < height; ++y) {
            auto* row = reinterpret_cast<QRgb*>(chosen.scanLine(y));
            for (int x = 0; x < width; ++x) row[x] = qFromBigEndian<quint32>(raw + (y * width + x) * 4);
        }
    }
    data.endArray();
    return chosen;
}

QImage itemIcon(const QVariantMap& values) {
    const bool attention = values.value(QStringLiteral("Status")).toString() == QStringLiteral("NeedsAttention");
    const auto name = attention ? QStringLiteral("AttentionIconName") : QStringLiteral("IconName");
    QImage image;
    const auto icon = Applications::icon(values.value(name).toString());
    if (!icon.isNull()) image = icon.pixmap(2 * ShellMetrics::icon).toImage();
    if (image.isNull()) image = pixmap(values.value(attention ? QStringLiteral("AttentionIconPixmap")
                                                             : QStringLiteral("IconPixmap")));
    if (image.isNull() && attention) image = pixmap(values.value(QStringLiteral("IconPixmap")));
    return image.isNull() ? QImage() : ShellTheme::monochrome(image);
}

}  // namespace

PanelTray::PanelTray()
    : watcher_(watcherService, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForOwnerChange),
      owners_(QString{}, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForUnregistration) {
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString&, const QString&, const QString& owner) {
        if (owner.isEmpty() && exportsWatcher_ && !ownsWatcher_) {
            ownsWatcher_ = QDBusConnection::sessionBus().registerService(watcherService);
        }
        connectWatcher();
    });
    connect(&owners_, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString& service) {
        const auto items = localItems_;
        for (const auto& address : items) {
            if (serviceName(address) != service) continue;
            localItems_.removeAll(address);
            emit StatusNotifierItemUnregistered(address);
        }
        owners_.removeWatchedService(service);
    });
}

PanelTray::~PanelTray() {
    auto bus = QDBusConnection::sessionBus();
    if (ownsWatcher_) bus.unregisterService(watcherService);
    if (!hostName_.isEmpty()) bus.unregisterService(hostName_);
    if (exportsWatcher_) bus.unregisterObject(watcherPath);
}

void PanelTray::start() {
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    if (qEnvironmentVariableIntValue("SILENWM_NESTED") == 0) {
        const auto host = QStringLiteral("org.kde.StatusNotifierHost-%1").arg(QCoreApplication::applicationPid());
        if (bus.registerService(host)) hostName_ = host;
        exportsWatcher_ = bus.registerObject(watcherPath, this, QDBusConnection::ExportScriptableContents);
        if (exportsWatcher_) ownsWatcher_ = bus.registerService(watcherService);
    }
    bus.connect(watcherService, watcherPath, watcherService, QStringLiteral("StatusNotifierItemRegistered"),
                this, SLOT(itemRegistered(QString)));
    bus.connect(watcherService, watcherPath, watcherService, QStringLiteral("StatusNotifierItemUnregistered"),
                this, SLOT(itemUnregistered(QString)));
    connectWatcher();
}

void PanelTray::connectWatcher() {
    ++watcherGeneration_;
    const auto addresses = remoteItems_;
    for (const auto& address : addresses) itemUnregistered(address);
    if (!hostName_.isEmpty() && !ownsWatcher_) {
        auto registerHost = QDBusMessage::createMethodCall(watcherService, watcherPath, watcherService,
                                                           QStringLiteral("RegisterStatusNotifierHost"));
        registerHost << hostName_;
        QDBusConnection::sessionBus().asyncCall(registerHost);
    }
    refreshItems();
}

void PanelTray::RegisterStatusNotifierItem(const QString& service) {
    if (!calledFromDBus() || !ownsWatcher_ || service.isEmpty()) return;
    const auto sender = message().service();
    const auto address = service.startsWith(u'/') ? sender + service : service + itemPath;
    if (localItems_.contains(address)) return;
    auto request = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("GetNameOwner"));
    request << serviceName(address);
    auto* response = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request), this);
    connect(response, &QDBusPendingCallWatcher::finished, this, [this, address, sender](auto* result) {
        const QDBusPendingReply<QString> reply = *result;
        if (!reply.isError() && reply.value() == sender && !localItems_.contains(address)) {
            localItems_.append(address);
            owners_.addWatchedService(serviceName(address));
            emit StatusNotifierItemRegistered(address);
        }
        result->deleteLater();
    });
}

void PanelTray::RegisterStatusNotifierHost(const QString&) {
    if (ownsWatcher_) emit StatusNotifierHostRegistered();
}

void PanelTray::refreshItems() {
    auto request = QDBusMessage::createMethodCall(watcherService, watcherPath, properties, QStringLiteral("Get"));
    request << watcherService << QStringLiteral("RegisteredStatusNotifierItems");
    const auto generation = watcherGeneration_;
    const auto revision = revision_;
    auto* response = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request), this);
    connect(response, &QDBusPendingCallWatcher::finished, this, [this, generation, revision](auto* result) {
        const QDBusPendingReply<QDBusVariant> reply = *result;
        result->deleteLater();
        if (generation != watcherGeneration_ || reply.isError()) return;
        if (revision != revision_) {
            refreshItems();
            return;
        }
        const auto addresses = reply.value().variant().toStringList();
        const auto previous = remoteItems_;
        for (const auto& address : previous) if (!addresses.contains(address)) itemUnregistered(address);
        for (const auto& address : addresses) itemRegistered(address);
    });
}

void PanelTray::observeItem(const QString& address, bool subscribe) {
    auto bus = QDBusConnection::sessionBus();
    for (const auto& signal : {QStringLiteral("NewIcon"), QStringLiteral("NewAttentionIcon"),
                               QStringLiteral("NewStatus"), QStringLiteral("NewTitle")}) {
        if (subscribe) {
            bus.connect(serviceName(address), objectPath(address), itemInterface, signal, this, SLOT(itemUpdated()));
        } else {
            bus.disconnect(serviceName(address), objectPath(address), itemInterface, signal, this, SLOT(itemUpdated()));
        }
    }
}

void PanelTray::itemRegistered(const QString& address) {
    ++revision_;
    if (address.isEmpty() || remoteItems_.contains(address)) return;
    remoteItems_.append(address);
    observeItem(address, true);
    refreshItem(address);
}

void PanelTray::itemUnregistered(const QString& address) {
    ++revision_;
    if (!remoteItems_.removeAll(address)) return;
    observeItem(address, false);
    itemQueries_.remove(address);
    if (items_.remove(address)) emit changed();
}

void PanelTray::itemUpdated() {
    for (const auto& address : remoteItems_) refreshItem(address);
}

void PanelTray::refreshItem(const QString& address) {
    auto request = QDBusMessage::createMethodCall(serviceName(address), objectPath(address),
                                                  properties, QStringLiteral("GetAll"));
    request << itemInterface;
    const auto revision = ++nextQuery_;
    itemQueries_.insert(address, revision);
    auto* response = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request), this);
    connect(response, &QDBusPendingCallWatcher::finished, this, [this, address, revision](auto* result) {
        const QDBusPendingReply<QVariantMap> reply = *result;
        result->deleteLater();
        if (itemQueries_.value(address) != revision) return;
        const auto values = reply.isError() ? QVariantMap{} : reply.value();
        const auto image = itemIcon(values);
        if (image.isNull() || values.value(QStringLiteral("Status")).toString() == QStringLiteral("Passive")) {
            if (items_.remove(address)) emit changed();
            return;
        }
        const auto label = values.value(QStringLiteral("Title"), values.value(QStringLiteral("Id"))).toString();
        items_.insert(address, {address, label, image, values.value(QStringLiteral("ItemIsMenu")).toBool()});
        emit changed();
    });
}

QVector<PanelTray::Item> PanelTray::items() const {
    QVector<Item> result;
    for (const auto& address : remoteItems_) {
        if (const auto it = items_.constFind(address); it != items_.constEnd()) result.append(it.value());
    }
    return result;
}

void PanelTray::activate(const QString& address, QPoint position, bool menu) {
    const auto it = items_.constFind(address);
    if (it == items_.constEnd()) return;
    auto action = QDBusMessage::createMethodCall(serviceName(address), objectPath(address), itemInterface,
        menu || it->menuOnly ? QStringLiteral("ContextMenu") : QStringLiteral("Activate"));
    action << position.x() << position.y();
    QDBusConnection::sessionBus().asyncCall(action);
}

}  // namespace silenwm
