#pragma once

#include <QDBusContext>
#include <QDBusServiceWatcher>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QStringList>

namespace silenwm {

class PanelTray : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
    Q_PROPERTY(QStringList RegisteredStatusNotifierItems READ registeredItems)
    Q_PROPERTY(bool IsStatusNotifierHostRegistered READ hostRegistered)
    Q_PROPERTY(int ProtocolVersion READ protocolVersion)

public:
    struct Item {
        QString address;
        QString label;
        QImage icon;
        bool menuOnly = false;
    };

    PanelTray();
    ~PanelTray() override;
    void start();
    QVector<Item> items() const;
    void activate(const QString& address, QPoint position, bool menu = false);

    QStringList registeredItems() const { return localItems_; }
    bool hostRegistered() const { return ownsWatcher_; }
    int protocolVersion() const { return 0; }

signals:
    void changed();
    Q_SCRIPTABLE void StatusNotifierItemRegistered(const QString& service);
    Q_SCRIPTABLE void StatusNotifierItemUnregistered(const QString& service);
    Q_SCRIPTABLE void StatusNotifierHostRegistered();
    Q_SCRIPTABLE void StatusNotifierHostUnregistered();

private slots:
    Q_SCRIPTABLE void RegisterStatusNotifierItem(const QString& service);
    Q_SCRIPTABLE void RegisterStatusNotifierHost(const QString& service);
    void itemRegistered(const QString& address);
    void itemUnregistered(const QString& address);
    void itemUpdated();

private:
    void connectWatcher();
    void refreshItems();
    void refreshItem(const QString& address);
    void observeItem(const QString& address, bool subscribe);

    QDBusServiceWatcher watcher_, owners_;
    QStringList localItems_, remoteItems_;
    QHash<QString, Item> items_;
    QHash<QString, unsigned> itemQueries_;
    QString hostName_;
    unsigned watcherGeneration_ = 0;
    unsigned revision_ = 0;
    unsigned nextQuery_ = 0;
    bool exportsWatcher_ = false;
    bool ownsWatcher_ = false;
};

}  // namespace silenwm
