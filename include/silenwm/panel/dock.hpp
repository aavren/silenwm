#pragma once

#include "silenwm/shell/applications.hpp"
#include "silenwm/shell/ipc_client.hpp"
#include "silenwm/shell/menu.hpp"
#include "silenwm/shell/windows.hpp"

#include <QTimer>

namespace silenwm {

struct Config;

class Dock {
public:
    Dock(const Config& config, QString socket, QString output);
    bool start();
    void retune(const Config& config);

private:
    struct Group {
        QString key;
        const ApplicationEntry* app = nullptr;
        QIcon icon;
        QVector<ShellWindow> windows;
    };

    void update(const QJsonObject& snapshot);
    void rebuild();
    void paint(QPainter& painter, QSize size);
    void click(QPointF p, bool menu);
    void hover(QPointF p);
    void resize();
    void closeWindow(QPointF p);
    void contextMenu(const Group& group, QPointF point, bool closeActions);
    QRect itemRect(int index) const;
    int itemAt(QPointF point) const;
    QString itemKey(int index) const;
    void showTooltip(QString text, int index);
    void hideTooltip();

    ShellTheme theme_;
    Applications apps_;
    QVector<Group> groups_;
    QVector<ShellWindow> windows_;
    QString output_;
    std::unique_ptr<LayerWindow> window_;
    HoverFeedback hoverFeedback_;
    IpcClient ipc_;
    ShellMenu menu_;
    QTimer hide_, tooltipTimer_;
    std::unique_ptr<LayerWindow> tooltip_;
    QSize size_;
    int visible_ = 0;
    int first_ = 0;
    int hover_ = -1;
    int panelHeight_;
    unsigned surfaceGeneration_ = 0;
    int iconSize_;
    int itemHeight_;
    int radius_;
    int opacity_;
    QString indicator_;
    bool localOnly_;
    bool right_;
    bool autoHide_;
    bool reserve_;
    bool shown_;
};

} // namespace silenwm
