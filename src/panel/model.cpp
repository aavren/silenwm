#include "silenwm/panel/model.hpp"

#include <QJsonArray>
#include <algorithm>

namespace silenwm {

PanelState panelState(const QJsonObject& snapshot, QString output, bool showEmpty) {
    PanelState state;
    state.connected = !snapshot.isEmpty();
    if (output.isEmpty()) {
        for (const auto& value : snapshot.value(QStringLiteral("outputs")).toArray()) {
            const auto item = value.toObject();
            if (output.isEmpty() || item.value(QStringLiteral("focused")).toBool()) {
                output = item.value(QStringLiteral("name")).toString();
            }
        }
    }
    state.output = std::move(output);

    for (const auto& value : snapshot.value(QStringLiteral("workspaces")).toArray()) {
        const auto workspace = value.toObject();
        if (state.output.isEmpty() || workspace.value(QStringLiteral("output")).toString() != state.output)
            continue;
        const bool active = workspace.value(QStringLiteral("active")).toBool();
        const bool occupied = workspace.value(QStringLiteral("windows")).toInt() > 0;
        if (showEmpty || active || occupied) {
            state.workspaces.push_back({workspace.value(QStringLiteral("index")).toInt(), active, occupied, workspace.value(QStringLiteral("name")).toString()});
        }
    }

    for (const auto& value : snapshot.value(QStringLiteral("windows")).toArray()) {
        const auto window = value.toObject();
        if (window.value(QStringLiteral("focused")).toBool() &&
            window.value(QStringLiteral("output")).toString() == state.output) {
            state.focusedTitle = window.value(QStringLiteral("title")).toString().simplified();
            if (state.focusedTitle.isEmpty())
                state.focusedTitle = window.value(QStringLiteral("app_id")).toString();
            break;
        }
    }
    return state;
}

int centeredClockWidth(int length, int left, int right, int preferred) {
    return std::clamp(length - 2 * std::max(left, length - right), 0, preferred);
}

}  // namespace silenwm
