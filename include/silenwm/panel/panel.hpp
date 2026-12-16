#pragma once

#include "silenwm/common/config.hpp"
#include "silenwm/shell/ipc_client.hpp"
#include "silenwm/panel/model.hpp"
#include "silenwm/panel/status.hpp"
#include "silenwm/panel/system_menus.hpp"
#include "silenwm/panel/tray.hpp"
#include "silenwm/shell/layer_window.hpp"
#include "silenwm/shell/theme.hpp"

#include <QRect>
#include <QTimer>

#include <memory>

namespace silenwm {

class Panel {
public:
    Panel(const Config& config, QString socket, QString output);
    bool start();
    void retune(const Config& config);

private:
    struct Hit {
        QRect rect;
        QString key;
        QString tooltip;
        QJsonObject request;
        QString trayAddress;
    };

    void paint(QPainter& painter, QSize size);
    void click(QPointF point, bool secondary = false);
    void scroll(double delta);
    void updateState(const QJsonObject& snapshot);
    bool refreshModel();
    void updateHover(QPointF point);
    void showTooltip();
    void scheduleClock();
    void drawControl(QPainter& painter, const QRect& rect, const QString& key, bool active = false);
    QPoint trayPosition(QPoint local) const;

    ShellTheme theme_;
    LayerWindow window_;
    HoverFeedback hover_;
    IpcClient ipc_;
    PanelStatus status_;
    SystemMenus menus_;
    // Shared by every panel in the process: only one StatusNotifier watcher can own the D-Bus name.
    std::shared_ptr<PanelTray> tray_;
    QTimer clock_, tooltipTimer_;
    QJsonObject snapshot_;
    PanelState state_;
    QList<Hit> hits_;
    QRect workspaceArea_;
    QSize size_;
    QString hoverKey_;
    QString modelOutput_;
    bool snapshotDirty_ = true;
    int workspaceOffset_ = 0;
    int activeWorkspace_ = -1;
    const Qt::Edge edge_;
    const bool vertical_;
    PanelConfig config_;
    const bool showEmpty_;
    const bool showTitle_;
};

Qt::Edge panelEdge(PanelConfig::Position position);

}  // namespace silenwm
