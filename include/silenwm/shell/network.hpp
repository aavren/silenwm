#pragma once

#include <QStringList>
#include <functional>

class QObject;

namespace silenwm {

struct WirelessPoint {
    QString name;
    QByteArray ssid;
    QString bssid;
    QString device;
    QString object;
    QString keyManagement;
};

QStringList nmFields(const QString& names, QStringList command);
QStringList nmSplit(const QString& line);
QString wifiKeyManagement(const QString& security);
void activateWireless(QObject* context, const WirelessPoint& point, QString password,
                      std::function<void(QString, QString)> done);

} // namespace silenwm
