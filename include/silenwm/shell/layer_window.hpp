#pragma once

#include <QPoint>
#include <QPointF>
#include <QSize>
#include <QString>

#include <functional>
#include <memory>

class QPainter;

namespace silenwm {

class LayerWindow {
public:
    enum class Role { Panel, Launcher, Dock, Menu, Tooltip, Background, Notification, Identify };

    struct Options {
        Role role = Role::Panel;
        Qt::Edge edge = Qt::TopEdge;
        int thickness = 0;
        QString output;
        QSize size{};
        int zone = 0;
        int topMargin = 0;
        int sideMargin = 0;
        bool fromLeft = false;
        bool fade = false;
    };

    struct Callbacks {
        std::function<void(QPainter&, QSize)> paint;
        std::function<void(QPointF)> click;
        std::function<void(double)> scroll;
        std::function<void(uint32_t, const QString&, bool)> key;
        std::function<void(QPointF)> pointerMoved = {};
        std::function<void(QPointF)> secondaryClick = {};
        std::function<void()> dismissed = {};
        std::function<void(QPointF, bool)> drag = {};
        std::function<void(QPointF)> middleClick = {};
    };

    LayerWindow(Options options, Callbacks callbacks);
    ~LayerWindow();

    bool start();
    void redraw();
    void fadeOut(std::function<void()> finished);
    void resize(QSize size, int zone);
    void showTooltip(QPoint position, QSize size, const std::function<void(QPainter&)>& paint);
    void hideTooltip();
    QString outputName() const;
    QSize outputSize() const;
    QPointF pointerPosition() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace silenwm
