#include "silenwm/panel/launcher_button.hpp"
#include "silenwm/common/logging.hpp"
#include <QMouseEvent>
#include <QIcon>
#include <QPainter>
#include <QStyleOption>

namespace silenwm {

LauncherButton::LauncherButton(QWidget* parent)
    : QPushButton(parent) {
    setObjectName("launcherButton");
    setFixedSize(32, 32);
    setToolTip("Application Launcher (Super+Space)");
    setCursor(Qt::PointingHandCursor);

    // Set icon - use a simple text for now
    setText("⋮");
    setFont(QFont("Noto Sans", 16, QFont::Bold));
}

void LauncherButton::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        emit launcher_activated();
    }
    QPushButton::mousePressEvent(event);
}

}  // namespace silenwm