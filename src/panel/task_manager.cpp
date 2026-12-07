#include "silenwm/panel/task_manager.hpp"
#include "silenwm/common/logging.hpp"
#include <QHBoxLayout>
#include <QPushButton>
#include <QIcon>
#include <QToolTip>
#include <QJsonObject>
#include <QJsonValue>

namespace silenwm {

TaskManager::TaskManager(QWidget* parent)
    : QWidget(parent) {
    setObjectName("taskManager");
    setup_ui();
}

void TaskManager::setup_ui() {
    layout_ = new QHBoxLayout(this);
    layout_->setContentsMargins(4, 2, 4, 2);
    layout_->setSpacing(2);
}

void TaskManager::add_window(const QJsonObject& window_data) {
    WindowInfo info;
    info.id = window_data["id"].toVariant().toULongLong();
    info.title = window_data["title"].toString();
    info.app_id = window_data["app_id"].toString();
    info.focused = window_data["focused"].toBool();
    info.floating = window_data["floating"].toBool();
    info.fullscreen = window_data["fullscreen"].toBool();
    info.workspace = window_data["workspace"].toInt(-1);

    windows_[info.id] = info;

    auto* btn = new QPushButton(this);
    btn->setObjectName("taskButton");
    btn->setCheckable(true);
    btn->setFixedHeight(28);
    btn->setMinimumWidth(120);
    btn->setMaximumWidth(200);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setToolTip(info.title);

    // Set icon from app_id (simplified)
    btn->setText(info.title.left(20));
    btn->setProperty("window_id", QVariant::fromValue(info.id));
    btn->setChecked(info.focused);

    connect(btn, &QPushButton::clicked, [this, id = info.id]() {
        emit window_activated(id);
    });

    window_buttons_[info.id] = btn;
    layout_->addWidget(btn);

    if (info.focused) {
        focused_window_id_ = info.id;
    }
}

void TaskManager::remove_window(uint64_t id) {
    windows_.remove(id);

    if (auto* btn = window_buttons_.take(id)) {
        layout_->removeWidget(btn);
        btn->deleteLater();
    }

    if (focused_window_id_ == id) {
        focused_window_id_ = 0;
        // Focus next window if any
        if (!window_buttons_.isEmpty()) {
            auto it = window_buttons_.begin();
            it.value()->setChecked(true);
            focused_window_id_ = it.key();
        }
    }
}

void TaskManager::focus_window(uint64_t id) {
    if (focused_window_id_ == id) return;

    if (auto* old_btn = window_buttons_.value(focused_window_id_)) {
        old_btn->setChecked(false);
    }

    if (auto* new_btn = window_buttons_.value(id)) {
        new_btn->setChecked(true);
    }

    focused_window_id_ = id;

    if (auto it = windows_.find(id); it != windows_.end()) {
        it->focused = true;
    }
}

void TaskManager::update_window_title(uint64_t id, const QString& title) {
    if (auto it = windows_.find(id); it != windows_.end()) {
        it->title = title;
    }

    if (auto* btn = window_buttons_.value(id)) {
        btn->setText(title.left(20));
        btn->setToolTip(title);
    }
}

void TaskManager::update_window_state(uint64_t id, const QJsonObject& state) {
    if (auto it = windows_.find(id); it != windows_.end()) {
        it->floating = state["floating"].toBool(it->floating);
        it->fullscreen = state["fullscreen"].toBool(it->fullscreen);
        it->workspace = state["workspace"].toInt(it->workspace);
    }
}

}  // namespace silenwm