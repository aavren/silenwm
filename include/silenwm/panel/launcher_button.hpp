#pragma once

#include <QPushButton>

namespace silenwm {

class LauncherButton : public QPushButton {
    Q_OBJECT

public:
    explicit LauncherButton(QWidget* parent = nullptr);

signals:
    void launcher_activated();

protected:
    void mousePressEvent(QMouseEvent* event) override;
};

}  // namespace silenwm