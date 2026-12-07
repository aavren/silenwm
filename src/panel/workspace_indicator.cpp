#include "silenwm/panel/workspace_indicator.hpp"
#include <QHBoxLayout>
#include <QPushButton>
#include <QMouseEvent>

namespace silenwm {

WorkspaceIndicator::WorkspaceIndicator(QWidget* parent)
    : QWidget(parent) {
    setObjectName("workspaceIndicator");
    setup_ui();
}

void WorkspaceIndicator::setup_ui() {
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);

    set_workspace_count(workspace_count_);
}

void WorkspaceIndicator::set_workspace_count(int count) {
    workspace_count_ = count;

    // Remove old buttons
    for (auto* btn : workspace_buttons_) {
        layout()->removeWidget(btn);
        btn->deleteLater();
    }
    workspace_buttons_.clear();

    // Create new buttons
    for (int i = 0; i < workspace_count_; ++i) {
        auto* btn = new QPushButton(QString::number(i + 1), this);
        btn->setObjectName("workspaceButton");
        btn->setFixedSize(28, 28);
        btn->setCheckable(true);
        btn->setProperty("index", i);
        btn->setCursor(Qt::PointingHandCursor);

        connect(btn, &QPushButton::clicked, [this, i]() {
            emit workspace_clicked(i);
        });

        workspace_buttons_.append(btn);
        layout()->addWidget(btn);
    }

    set_active_workspace(active_index_);
}

void WorkspaceIndicator::set_active_workspace(int index) {
    if (index < 0 || index >= workspace_buttons_.size()) return;

    active_index_ = index;

    for (int i = 0; i < workspace_buttons_.size(); ++i) {
        auto* btn = workspace_buttons_[i];
        btn->setChecked(i == index);
    }
}

void WorkspaceIndicator::set_workspace_occupied(int index, bool occupied) {
    if (index < 0 || index >= workspace_buttons_.size()) return;

    auto* btn = workspace_buttons_[index];
    btn->setProperty("occupied", occupied);
    btn->style()->unpolish(btn);
    btn->style()->polish(btn);
}

void WorkspaceIndicator::set_workspace_has_urgent(int index, bool urgent) {
    if (index < 0 || index >= workspace_buttons_.size()) return;

    auto* btn = workspace_buttons_[index];
    btn->setProperty("urgent", urgent);
    btn->style()->unpolish(btn);
    btn->style()->polish(btn);
}

}  // namespace silenwm