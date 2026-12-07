#pragma once

#include <QJsonObject>
#include <QVector>

namespace silenwm {

struct PanelWorkspace {
    int index;
    bool active;
    bool occupied;
    QString name;
    bool operator==(const PanelWorkspace&) const = default;
};

struct PanelState {
    QString output;
    QVector<PanelWorkspace> workspaces;
    QString focusedTitle;
    bool connected = false;
    bool operator==(const PanelState&) const = default;
};

PanelState panelState(const QJsonObject& snapshot, QString output, bool showEmpty);
int centeredClockWidth(int length, int left, int right, int preferred);

}  // namespace silenwm
