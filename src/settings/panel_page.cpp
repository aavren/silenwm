#include "silenwm/settings/panel_page.hpp"
#include "silenwm/settings/settings_page.hpp"
#include "silenwm/common/config.hpp"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGroupBox>
#include <QFormLayout>
#include <QComboBox>
#include <QSpinBox>
#include <QCheckBox>
#include <QListWidget>
#include <QPushButton>
#include <QLabel>

namespace silenwm {

PanelPage::PanelPage(QWidget* parent)
    : SettingsPage(parent) {
    setup_ui();
}

void PanelPage::setup_ui() {
    setup_scroll_area();

    auto* content = findChild<QWidget*>();
    auto* layout = qobject_cast<QVBoxLayout*>(content->layout());

    // Position & Size group
    auto* pos_group = new QGroupBox("Position & Size");
    auto* pos_form = new QFormLayout(pos_group);
    pos_form->setLabelAlignment(Qt::AlignRight);
    pos_form->setSpacing(12);

    position_combo_ = new QComboBox();
    position_combo_->addItems({"Top", "Bottom", "Left", "Right"});
    pos_form->addRow("Position:", position_combo_);

    height_spin_ = new QSpinBox();
    height_spin_->setRange(16, 200);
    height_spin_->setValue(32);
    height_spin_->setSuffix(" px");
    pos_form->addRow("Height:", height_spin_);

    width_spin_ = new QSpinBox();
    width_spin_->setRange(0, 10000);
    width_spin_->setValue(0);
    width_spin_->setSuffix(" px (0 = full)");
    width_spin_->setSpecialValueText("Full width");
    pos_form->addRow("Width:", width_spin_);

    layout->addWidget(pos_group);

    // Visibility group
    auto* vis_group = new QGroupBox("Visibility");
    auto* vis_layout = new QVBoxLayout(vis_group);

    visible_check_ = new QCheckBox("Visible");
    visible_check_->setChecked(true);
    connect(visible_check_, &QCheckBox::toggled, this, &PanelPage::apply_changes);
    vis_layout->addWidget(visible_check_);

    auto_hide_check_ = new QCheckBox("Auto-hide");
    connect(auto_hide_check_, &QCheckBox::toggled, this, &PanelPage::apply_changes);
    vis_layout->addWidget(auto_hide_check_);

    layout->addWidget(vis_group);

    // Modules group
    auto* mod_group = new QGroupBox("Modules (drag to reorder)");
    auto* mod_layout = new QVBoxLayout(mod_group);

    modules_list_ = new QListWidget();
    modules_list_->setDragDropMode(QAbstractItemView::InternalMove);
    modules_list_->setDefaultDropAction(Qt::MoveAction);
    modules_list_->setAlternatingRowColors(true);
    modules_list_->setSelectionMode(QAbstractItemView::SingleSelection);
    connect(modules_list_, &QListWidget::modelReset, this, &PanelPage::apply_changes);

    QStringList default_modules = {
        "launcher", "workspaces", "tasks", "tray",
        "network", "audio", "battery", "clock",
        "notifications", "power"
    };

    for (const auto& mod : default_modules) {
        auto* item = new QListWidgetItem(mod);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
        modules_list_->addItem(item);
    }

    mod_layout->addWidget(modules_list_);
    layout->addWidget(mod_group);

    layout->addStretch();
}

void PanelPage::load_config(const Config& config) {
    int pos_index = 0;
    switch (config.panel.position) {
        case PanelConfig::Position::Top: pos_index = 0; break;
        case PanelConfig::Position::Bottom: pos_index = 1; break;
        case PanelConfig::Position::Left: pos_index = 2; break;
        case PanelConfig::Position::Right: pos_index = 3; break;
    }
    position_combo_->setCurrentIndex(pos_index);
    height_spin_->setValue(config.panel.height);
    width_spin_->setValue(config.panel.width);
    visible_check_->setChecked(config.panel.visible);
    auto_hide_check_->setChecked(config.panel.auto_hide);

    // Update modules list
    for (int i = 0; i < modules_list_->count(); ++i) {
        auto* item = modules_list_->item(i);
        QString mod = item->text();
        bool enabled = std::find(config.panel.modules.begin(), config.panel.modules.end(), mod.toStdString()) != config.panel.modules.end();
        item->setCheckState(enabled ? Qt::Checked : Qt::Unchecked);
    }
}

void PanelPage::save_config(Config& config) {
    switch (position_combo_->currentIndex()) {
        case 0: config.panel.position = PanelConfig::Position::Top; break;
        case 1: config.panel.position = PanelConfig::Position::Bottom; break;
        case 2: config.panel.position = PanelConfig::Position::Left; break;
        case 3: config.panel.position = PanelConfig::Position::Right; break;
    }

    config.panel.height = height_spin_->value();
    config.panel.width = width_spin_->value();
    config.panel.visible = visible_check_->isChecked();
    config.panel.auto_hide = auto_hide_check_->isChecked();

    config.panel.modules.clear();
    for (int i = 0; i < modules_list_->count(); ++i) {
        auto* item = modules_list_->item(i);
        if (item->checkState() == Qt::Checked) {
            config.panel.modules.push_back(item->text().toStdString());
        }
    }
}

void PanelPage::apply_changes() {
    emit config_changed();
}

}  // namespace silenwm