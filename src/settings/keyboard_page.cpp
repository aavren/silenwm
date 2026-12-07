#include "silenwm/settings/keyboard_page.hpp"
#include "silenwm/settings/settings_page.hpp"
#include "silenwm/common/config.hpp"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGroupBox>
#include <QFormLayout>
#include <QTableWidget>
#include <QHeaderView>
#include <QLineEdit>
#include <QSpinBox>
#include <QPushButton>
#include <QKeyEvent>
#include <QLabel>

namespace silenwm {

KeyboardPage::KeyboardPage(QWidget* parent)
    : SettingsPage(parent) {
    setup_ui();
}

void KeyboardPage::setup_ui() {
    setup_scroll_area();

    auto* content = findChild<QWidget*>();
    auto* layout = qobject_cast<QVBoxLayout*>(content->layout());

    // Keyboard layout group
    auto* layout_group = new QGroupBox("Keyboard Layout");
    auto* layout_form = new QFormLayout(layout_group);
    layout_form->setLabelAlignment(Qt::AlignRight);
    layout_form->setSpacing(12);

    layout_edit_ = new QLineEdit();
    layout_edit_->setPlaceholderText("us");
    layout_form->addRow("Layout:", layout_edit_);

    variant_edit_ = new QLineEdit();
    variant_edit_->setPlaceholderText("");
    layout_form->addRow("Variant:", variant_edit_);

    options_edit_ = new QLineEdit();
    options_edit_->setPlaceholderText("e.g., ctrl:swapcaps");
    layout_form->addRow("Options:", options_edit_);

    layout->addWidget(layout_group);

    // Repeat settings group
    auto* repeat_group = new QGroupBox("Key Repeat");
    auto* repeat_form = new QFormLayout(repeat_group);
    repeat_form->setLabelAlignment(Qt::AlignRight);
    repeat_form->setSpacing(12);

    repeat_rate_ = new QSpinBox();
    repeat_rate_->setRange(1, 100);
    repeat_rate_->setSuffix(" Hz");
    repeat_rate_->setValue(25);
    repeat_form->addRow("Repeat Rate:", repeat_rate_);

    repeat_delay_ = new QSpinBox();
    repeat_delay_->setRange(100, 2000);
    repeat_delay_->setSuffix(" ms");
    repeat_delay_->setValue(200);
    repeat_form->addRow("Repeat Delay:", repeat_delay_);

    layout->addWidget(repeat_group);

    // Keybindings group
    auto* kb_group = new QGroupBox("Keybindings");
    auto* kb_layout = new QVBoxLayout(kb_group);

    auto* kb_label = new QLabel("Click a keybinding to change it. Press Escape to cancel.");
    kb_label->setObjectName("description");
    kb_label->setWordWrap(true);
    kb_layout->addWidget(kb_label);

    keybindings_table_ = new QTableWidget();
    keybindings_table_->setColumnCount(2);
    keybindings_table_->setHorizontalHeaderLabels({"Action", "Keybinding"});
    keybindings_table_->horizontalHeader()->setStretchLastSection(true);
    keybindings_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    keybindings_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    keybindings_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    keybindings_table_->setAlternatingRowColors(true);
    keybindings_table_->installEventFilter(this);

    kb_layout->addWidget(keybindings_table_);
    layout->addWidget(kb_group);

    layout->addStretch();

    setup_keybindings_table();
}

void KeyboardPage::setup_keybindings_table() {
    struct KeybindingInfo {
        QString action;
        QString default_keys;
        QString config_key;
    };

    std::vector<KeybindingInfo> keybindings = {
        {"Terminal", "Super+Return", "terminal"},
        {"Application Launcher", "Super+Space", "launcher"},
        {"Close Window", "Super+Q", "close_window"},
        {"Toggle Floating", "Super+F", "toggle_floating"},
        {"Toggle Fullscreen", "Super+Shift+F", "toggle_fullscreen"},
        {"Focus Left", "Super+H", "focus_left"},
        {"Focus Down", "Super+J", "focus_down"},
        {"Focus Up", "Super+K", "focus_up"},
        {"Focus Right", "Super+L", "focus_right"},
        {"Move Left", "Super+Shift+H", "move_left"},
        {"Move Down", "Super+Shift+J", "move_down"},
        {"Move Up", "Super+Shift+K", "move_up"},
        {"Move Right", "Super+Shift+L", "move_right"},
        {"Workspace 1", "Super+1", "workspace_1"},
        {"Workspace 2", "Super+2", "workspace_2"},
        {"Workspace 3", "Super+3", "workspace_3"},
        {"Workspace 4", "Super+4", "workspace_4"},
        {"Workspace 5", "Super+5", "workspace_5"},
        {"Workspace 6", "Super+6", "workspace_6"},
        {"Workspace 7", "Super+7", "workspace_7"},
        {"Workspace 8", "Super+8", "workspace_8"},
        {"Workspace 9", "Super+9", "workspace_9"},
        {"Move to Workspace 1", "Super+Shift+1", "move_to_workspace_1"},
        {"Move to Workspace 2", "Super+Shift+2", "move_to_workspace_2"},
        {"Move to Workspace 3", "Super+Shift+3", "move_to_workspace_3"},
        {"Move to Workspace 4", "Super+Shift+4", "move_to_workspace_4"},
        {"Move to Workspace 5", "Super+Shift+5", "move_to_workspace_5"},
        {"Move to Workspace 6", "Super+Shift+6", "move_to_workspace_6"},
        {"Move to Workspace 7", "Super+Shift+7", "move_to_workspace_7"},
        {"Move to Workspace 8", "Super+Shift+8", "move_to_workspace_8"},
        {"Move to Workspace 9", "Super+Shift+9", "move_to_workspace_9"},
        {"Open Settings", "Super+I", "open_settings"},
        {"Reload Config", "Super+Shift+R", "reload_config"},
    };

    keybindings_table_->setRowCount(keybindings.size());

    for (size_t i = 0; i < keybindings.size(); ++i) {
        const auto& kb = keybindings[i];
        keybindings_table_->setItem(i, 0, new QTableWidgetItem(kb.action));
        keybindings_table_->setItem(i, 1, new QTableWidgetItem(kb.default_keys));
        keybindings_table_->item(i, 1)->setData(Qt::UserRole, kb.config_key);
        keybindings_table_->item(i, 1)->setTextAlignment(Qt::AlignCenter);
    }
}

bool KeyboardPage::eventFilter(QObject* watched, QEvent* event) {
    if (watched == keybindings_table_ && event->type() == QEvent::KeyPress) {
        auto* key_event = static_cast<QKeyEvent*>(event);
        if (key_event->key() == Qt::Key_Escape) {
            keybindings_table_->clearSelection();
            return true;
        }

        auto items = keybindings_table_->selectedItems();
        if (!items.empty() && items[0]->column() == 1) {
            QString keys;
            if (key_event->modifiers() & Qt::ControlModifier) keys += "Ctrl+";
            if (key_event->modifiers() & Qt::AltModifier) keys += "Alt+";
            if (key_event->modifiers() & Qt::ShiftModifier) keys += "Shift+";
            if (key_event->modifiers() & Qt::MetaModifier) keys += "Super+";

            int key = key_event->key();
            if (key != Qt::Key_Control && key != Qt::Key_Alt &&
                key != Qt::Key_Shift && key != Qt::Key_Meta) {
                keys += QKeySequence(key).toString(QKeySequence::NativeText);
                items[0]->setText(keys);
                emit config_changed();
            }
            return true;
        }
    }
    return SettingsPage::eventFilter(watched, event);
}

void KeyboardPage::load_config(const Config& config) {
    layout_edit_->setText(QString::fromStdString(config.input.keyboard.layout));
    variant_edit_->setText(QString::fromStdString(config.input.keyboard.variant));
    options_edit_->setText(QString::fromStdString(config.input.keyboard.options));
    repeat_rate_->setValue(config.input.keyboard.repeat_rate);
    repeat_delay_->setValue(config.input.keyboard.repeat_delay);

    for (int row = 0; row < keybindings_table_->rowCount(); ++row) {
        QString config_key = keybindings_table_->item(row, 1)->data(Qt::UserRole).toString();
        QString value;

        // Map config_key to config value (simplified)
        #define GET_KB(key) if (config_key == #key) value = QString::fromStdString(config.keybindings.key)
        GET_KB(terminal);
        GET_KB(launcher);
        GET_KB(close_window);
        GET_KB(toggle_floating);
        GET_KB(toggle_fullscreen);
        GET_KB(focus_left);
        GET_KB(focus_down);
        GET_KB(focus_up);
        GET_KB(focus_right);
        GET_KB(move_left);
        GET_KB(move_down);
        GET_KB(move_up);
        GET_KB(move_right);
        GET_KB(workspace_1);
        GET_KB(workspace_2);
        GET_KB(workspace_3);
        GET_KB(workspace_4);
        GET_KB(workspace_5);
        GET_KB(workspace_6);
        GET_KB(workspace_7);
        GET_KB(workspace_8);
        GET_KB(workspace_9);
        GET_KB(move_to_workspace_1);
        GET_KB(move_to_workspace_2);
        GET_KB(move_to_workspace_3);
        GET_KB(move_to_workspace_4);
        GET_KB(move_to_workspace_5);
        GET_KB(move_to_workspace_6);
        GET_KB(move_to_workspace_7);
        GET_KB(move_to_workspace_8);
        GET_KB(move_to_workspace_9);
        GET_KB(open_settings);
        GET_KB(reload_config);
        #undef GET_KB

        if (!value.isEmpty()) {
            keybindings_table_->item(row, 1)->setText(value);
        }
    }
}

void KeyboardPage::save_config(Config& config) {
    config.input.keyboard.layout = layout_edit_->text().toStdString();
    config.input.keyboard.variant = variant_edit_->text().toStdString();
    config.input.keyboard.options = options_edit_->text().toStdString();
    config.input.keyboard.repeat_rate = repeat_rate_->value();
    config.input.keyboard.repeat_delay = repeat_delay_->value();

    for (int row = 0; row < keybindings_table_->rowCount(); ++row) {
        QString config_key = keybindings_table_->item(row, 1)->data(Qt::UserRole).toString();
        QString value = keybindings_table_->item(row, 1)->text();

        #define SET_KB(key) if (config_key == #key) config.keybindings.key = value.toStdString()
        SET_KB(terminal);
        SET_KB(launcher);
        SET_KB(close_window);
        SET_KB(toggle_floating);
        SET_KB(toggle_fullscreen);
        SET_KB(focus_left);
        SET_KB(focus_down);
        SET_KB(focus_up);
        SET_KB(focus_right);
        SET_KB(move_left);
        SET_KB(move_down);
        SET_KB(move_up);
        SET_KB(move_right);
        SET_KB(workspace_1);
        SET_KB(workspace_2);
        SET_KB(workspace_3);
        SET_KB(workspace_4);
        SET_KB(workspace_5);
        SET_KB(workspace_6);
        SET_KB(workspace_7);
        SET_KB(workspace_8);
        SET_KB(workspace_9);
        SET_KB(move_to_workspace_1);
        SET_KB(move_to_workspace_2);
        SET_KB(move_to_workspace_3);
        SET_KB(move_to_workspace_4);
        SET_KB(move_to_workspace_5);
        SET_KB(move_to_workspace_6);
        SET_KB(move_to_workspace_7);
        SET_KB(move_to_workspace_8);
        SET_KB(move_to_workspace_9);
        SET_KB(open_settings);
        SET_KB(reload_config);
        #undef SET_KB
    }
}

void KeyboardPage::apply_changes() {
    emit config_changed();
}

}  // namespace silenwm