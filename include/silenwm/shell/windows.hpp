#pragma once

#include <QJsonObject>
#include <QString>
#include <QVector>

namespace silenwm {

struct ShellWindow {
    qint64 id;
    QString title;
    QString appId;
    QString output;
    int workspace;
    bool focused;
    bool operator==(const ShellWindow&) const = default;
};

QVector<ShellWindow> runningWindows(const QJsonObject& snapshot);
QJsonObject windowCommand(const QString& command, qint64 id);

} // namespace silenwm
