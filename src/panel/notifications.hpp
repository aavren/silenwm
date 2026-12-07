#pragma once

#include "silenwm/common/config.hpp"
#include "silenwm/shell/layer_window.hpp"
#include "silenwm/shell/theme.hpp"

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

namespace silenwm {

class Notifications : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
public:
    explicit Notifications(const Config& config);
    ~Notifications() override;
    void update(const Config& config);

public slots:
    uint Notify(const QString& app, uint replaces, const QString& icon, const QString& summary,
                const QString& body, const QStringList& actions, const QVariantMap& hints, int timeout);
    void CloseNotification(uint id);
    QStringList GetCapabilities() const;
    QString GetServerInformation(QString& vendor, QString& version, QString& protocol) const;
    QStringList GetSilenHistory() const;

signals:
    void NotificationClosed(uint id, uint reason);

private:
    void close(uint reason);
    void show();
    ShellTheme theme_;
    NotificationConfig config_;
    std::unique_ptr<LayerWindow> window_;
    QTimer expire_;
    QStringList history_;
    QString app_, summary_, body_;
    uint nextId_ = 1, active_ = 0;
    bool registered_ = false;
};

} // namespace silenwm
