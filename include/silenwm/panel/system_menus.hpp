#pragma once

#include "silenwm/panel/status.hpp"
#include "silenwm/shell/ipc_client.hpp"
#include "silenwm/shell/menu.hpp"

#include <QJsonArray>
#include <QObject>

namespace silenwm {

class SystemMenus : public QObject {
public:
    enum class Kind { Network, Audio, Session };
    SystemMenus(const ShellTheme& theme, PanelStatus& status, IpcClient& ipc);
    void open(Kind kind, QString output, int side);

private:
    struct AccessPoint {
        QString name;
        QByteArray ssid;
        QString bssid;
        QString device;
        QString object;
        QString keyManagement;
    };

    using Rows = QVector<ShellMenu::Row>;
    using Result = std::function<void(bool, const QByteArray&)>;
    void run(const QString& program, QStringList args, Result result);
    void refresh();
    void render();
    void mutate(const QString& program, QStringList args);
    void queryNetwork();
    void queryAudio();
    void queryPower();
    void chooseNetwork(const AccessPoint& accessPoint);
    void connectWithPassword(const AccessPoint& accessPoint, QString password);
    void awaitNetwork(QString path, unsigned revision, int attempts);
    void networkResult(QString error);
    Rows networkRows();
    Rows audioRows();
    Rows sessionRows();
    void confirm(QString label, std::function<void()> action);
    void power(const QString& method);

    ShellMenu menu_;
    PanelStatus& status_;
    IpcClient& ipc_;
    Kind kind_ = Kind::Session;
    QString error_;
    QStringList allowedPower_;
    QString networkRadio_, connections_, accessPoints_, radios_;
    QString sink_, source_;
    QJsonArray sinks_, sources_;
    const QString nmcli_, pactl_, rfkill_;
    const bool nested_;
    unsigned revision_ = 0;
    bool confirming_ = false;
    bool busy_ = false;
};

} // namespace silenwm
