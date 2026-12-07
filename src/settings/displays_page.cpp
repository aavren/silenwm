#include "silenwm/settings/displays_page.hpp"
#include "silenwm/settings/settings_page.hpp"
#include "silenwm/common/config.hpp"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGroupBox>
#include <QTableWidget>
#include <QHeaderView>
#include <QPushButton>
#include <QComboBox>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QScreen>
#include <QGuiApplication>
#include <QLabel>

namespace silenwm {

DisplaysPage::DisplaysPage(QWidget* parent)
    : SettingsPage(parent) {
    setup_ui();
    refresh_displays();
}

void DisplaysPage::setup_ui() {
    setup_scroll_area();

    auto* content = findChild<QWidget*>();
    auto* layout = qobject_cast<QVBoxLayout*>(content->layout());

    // Toolbar
    auto* toolbar = new QHBoxLayout();
    toolbar->addStretch();

    refresh_btn_ = new QPushButton("󰜉 Refresh");
    connect(refresh_btn_, &QPushButton::clicked, this, &DisplaysPage::refresh_displays);
    toolbar->addWidget(refresh_btn_);

    apply_btn_ = new QPushButton("Apply");
    apply_btn_->setProperty("primary", true);
    connect(apply_btn_, &QPushButton::clicked, this, &DisplaysPage::apply_changes);
    toolbar->addWidget(apply_btn_);

    layout->addLayout(toolbar);

    // Display table
    auto* group = new QGroupBox("Displays");
    auto* group_layout = new QVBoxLayout(group);

    display_table_ = new QTableWidget();
    display_table_->setColumnCount(7);
    display_table_->setHorizontalHeaderLabels({
        "Display", "Resolution", "Refresh Rate", "Scale", "Orientation", "Position", "Enabled"
    });
    display_table_->horizontalHeader()->setStretchLastSection(true);
    display_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    display_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    display_table_->setAlternatingRowColors(true);

    group_layout->addWidget(display_table_);
    layout->addWidget(group);

    layout->addStretch();
}

void DisplaysPage::refresh_displays() {
    display_table_->setRowCount(0);

    auto screens = QGuiApplication::screens();
    for (int i = 0; i < screens.size(); ++i) {
        auto* screen = screens[i];
        int row = display_table_->rowCount();
        display_table_->insertRow(row);

        // Name
        display_table_->setItem(row, 0, new QTableWidgetItem(screen->name()));

        // Resolution
        QString res = QString("%1x%2").arg(screen->geometry().width()).arg(screen->geometry().height());
        display_table_->setItem(row, 1, new QTableWidgetItem(res));

        // Refresh rate
        auto* refresh_combo = new QComboBox();
        refresh_combo->addItem("Auto", 0);
        refresh_combo->addItem("60 Hz", 60000);
        refresh_combo->addItem("75 Hz", 75000);
        refresh_combo->addItem("120 Hz", 120000);
        refresh_combo->addItem("144 Hz", 144000);
        refresh_combo->addItem("240 Hz", 240000);
        display_table_->setCellWidget(row, 2, refresh_combo);

        // Scale
        auto* scale_spin = new QDoubleSpinBox();
        scale_spin->setRange(0.5, 3.0);
        scale_spin->setSingleStep(0.25);
        scale_spin->setValue(screen->devicePixelRatio());
        scale_spin->setSuffix("x");
        display_table_->setCellWidget(row, 3, scale_spin);

        // Orientation
        auto* orient_combo = new QComboBox();
        orient_combo->addItems({"Normal", "90°", "180°", "270°", "Flipped", "Flipped-90°", "Flipped-180°", "Flipped-270°"});
        display_table_->setCellWidget(row, 4, orient_combo);

        // Position
        auto* pos_widget = new QWidget();
        auto* pos_layout = new QHBoxLayout(pos_widget);
        pos_layout->setContentsMargins(4, 0, 4, 0);
        pos_layout->setSpacing(4);
        auto* x_spin = new QSpinBox();
        x_spin->setRange(-10000, 10000);
        x_spin->setValue(screen->geometry().x());
        x_spin->setSuffix(" x");
        auto* y_spin = new QSpinBox();
        y_spin->setRange(-10000, 10000);
        y_spin->setValue(screen->geometry().y());
        y_spin->setSuffix(" y");
        pos_layout->addWidget(x_spin);
        pos_layout->addWidget(y_spin);
        display_table_->setCellWidget(row, 5, pos_widget);

        // Enabled
        auto* enabled_check = new QCheckBox();
        enabled_check->setChecked(true);
        display_table_->setCellWidget(row, 6, enabled_check);
    }
}

void DisplaysPage::load_config(const Config& config) {
    // Load monitor rules from config
    refresh_displays();

    for (int row = 0; row < display_table_->rowCount(); ++row) {
        QString name = display_table_->item(row, 0)->text();

        for (const auto& rule : config.monitors.rules) {
            if (rule.name == name.toStdString()) {
                // Apply rule to UI
                if (auto* widget = display_table_->cellWidget(row, 2)) {
                    if (auto* combo = qobject_cast<QComboBox*>(widget)) {
                        if (rule.refresh_rate > 0) {
                            combo->setCurrentIndex(combo->findData(rule.refresh_rate));
                        }
                    }
                }
                if (auto* widget = display_table_->cellWidget(row, 3)) {
                    if (auto* spin = qobject_cast<QDoubleSpinBox*>(widget)) {
                        spin->setValue(rule.scale);
                    }
                }
                if (auto* widget = display_table_->cellWidget(row, 4)) {
                    if (auto* combo = qobject_cast<QComboBox*>(widget)) {
                        combo->setCurrentIndex(rule.transform);
                    }
                }
                if (auto* widget = display_table_->cellWidget(row, 5)) {
                    if (auto* pos = qobject_cast<QWidget*>(widget)) {
                        auto* layout = qobject_cast<QHBoxLayout*>(pos->layout());
                        if (layout) {
                            if (auto* x = qobject_cast<QSpinBox*>(layout->itemAt(0)->widget())) {
                                x->setValue(rule.x);
                            }
                            if (auto* y = qobject_cast<QSpinBox*>(layout->itemAt(1)->widget())) {
                                y->setValue(rule.y);
                            }
                        }
                    }
                }
                if (auto* widget = display_table_->cellWidget(row, 6)) {
                    if (auto* check = qobject_cast<QCheckBox*>(widget)) {
                        check->setChecked(rule.enabled);
                    }
                }
                break;
            }
        }
    }
}

void DisplaysPage::save_config(Config& config) {
    config.monitors.rules.clear();

    for (int row = 0; row < display_table_->rowCount(); ++row) {
        Config::MonitorConfig::MonitorRule rule;
        rule.name = display_table_->item(row, 0)->text().toStdString();

        if (auto* widget = display_table_->cellWidget(row, 2)) {
            if (auto* combo = qobject_cast<QComboBox*>(widget)) {
                rule.refresh_rate = combo->currentData().toInt();
            }
        }
        if (auto* widget = display_table_->cellWidget(row, 3)) {
            if (auto* spin = qobject_cast<QDoubleSpinBox*>(widget)) {
                rule.scale = spin->value();
            }
        }
        if (auto* widget = display_table_->cellWidget(row, 4)) {
            if (auto* combo = qobject_cast<QComboBox*>(widget)) {
                rule.transform = combo->currentIndex();
            }
        }
        if (auto* widget = display_table_->cellWidget(row, 5)) {
            if (auto* pos = qobject_cast<QWidget*>(widget)) {
                auto* layout = qobject_cast<QHBoxLayout*>(pos->layout());
                if (layout) {
                    if (auto* x = qobject_cast<QSpinBox*>(layout->itemAt(0)->widget())) {
                        rule.x = x->value();
                    }
                    if (auto* y = qobject_cast<QSpinBox*>(layout->itemAt(1)->widget())) {
                        rule.y = y->value();
                    }
                }
            }
        }
        if (auto* widget = display_table_->cellWidget(row, 6)) {
            if (auto* check = qobject_cast<QCheckBox*>(widget)) {
                rule.enabled = check->isChecked();
            }
        }

        config.monitors.rules.push_back(rule);
    }
}

void DisplaysPage::apply_changes() {
    // Apply display configuration via IPC or directly
    emit config_changed();
}

}  // namespace silenwm