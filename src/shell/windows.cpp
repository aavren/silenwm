#include "silenwm/shell/windows.hpp"

#include <QJsonArray>

#include <algorithm>

namespace silenwm {

QVector<ShellWindow> runningWindows(const QJsonObject& snapshot) {
    QVector<ShellWindow> windows;
    for (const auto& value : snapshot.value(QStringLiteral("windows")).toArray()) {
        const auto object = value.toObject();
        const auto id = object.value(QStringLiteral("id")).toInteger();
        if (id <= 0 || !object.value(QStringLiteral("manageable")).toBool(true)) continue;
        auto appId = object.value(QStringLiteral("app_id")).toString();
        auto title = object.value(QStringLiteral("title")).toString().simplified();
        if (title.isEmpty()) title = appId;
        if (title.isEmpty()) title = QStringLiteral("Untitled window");
        windows.append({id, std::move(title), std::move(appId), object.value(QStringLiteral("output")).toString(),
                        object.value(QStringLiteral("workspace")).toInt(), object.value(QStringLiteral("focused")).toBool()});
    }
    std::ranges::stable_sort(windows, [](const auto& a, const auto& b) { return a.focused && !b.focused; });
    return windows;
}

QJsonObject windowCommand(const QString& command, qint64 id) {
    return {{QStringLiteral("command"), command}, {QStringLiteral("id"), id}};
}

} // namespace silenwm
