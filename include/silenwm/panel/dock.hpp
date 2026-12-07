#pragma once

#include "silenwm/panel/dock_pins.hpp"
#include "silenwm/shell/applications.hpp"
#include "silenwm/shell/ipc_client.hpp"
#include "silenwm/shell/menu.hpp"
#include "silenwm/shell/windows.hpp"

#include <QFileSystemWatcher>
#include <QProcess>
#include <QTimer>

namespace silenwm {

struct Config;

class Dock {
public:
    Dock(const Config& config, QString socket, QString output);
    bool start();

private:
    struct Group {
        QString key;
        const ApplicationEntry* app = nullptr;
        QIcon icon;
        QVector<ShellWindow> windows;
        bool pinned = false;
    };

    void update(const QJsonObject& snapshot);
    void rebuild();
    void refreshPins();
    void paint(QPainter& painter, QSize size);
    void click(QPointF p, bool menu);
    void hover(QPointF p);
    void resize();
    void launch(const ApplicationEntry* app);
    void closeWindow(QPointF p);
    void contextMenu(const Group& group, QPointF point);
    QRect itemRect(int index) const;
    int itemAt(QPointF point) const;
    int gapCount(int first, int count) const;
    QString itemKey(int index) const;
    void showTooltip(QString text, int index);
    void hideTooltip();

    ShellTheme theme_;
    Applications apps_;
    DockPins pins_;
    QStringList pinned_;
    QVector<Group> groups_;
    QVector<ShellWindow> windows_;
    QString output_;
    std::unique_ptr<LayerWindow> window_;
    HoverFeedback hoverFeedback_;
    IpcClient ipc_;
    ShellMenu menu_;
    QProcess process_;
    QFileSystemWatcher pinWatcher_;
    QTimer hide_, tooltipTimer_;
    std::unique_ptr<LayerWindow> tooltip_;
    QSize size_;
    int visible_ = 0;
    int first_ = 0;
    int divider_ = -1;
    int hover_ = -1;
    int panelHeight_;
    unsigned surfaceGeneration_ = 0;
    int iconSize_;
    bool right_;
    bool autoHide_;
    bool shown_;
};

} // namespace silenwm
