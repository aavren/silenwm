#include "window.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace silenwm {

void SettingsWindow::windowRules() {
    auto* list = new QListWidget(content_);
    list->setMinimumHeight(115);
    auto* controls = new QWidget(content_);
    auto* buttons = new QHBoxLayout(controls);
    buttons->setContentsMargins(0, 0, 0, 0);
    auto* add = new QPushButton("Add", controls);
    auto* edit = new QPushButton("Edit", controls);
    auto* remove = new QPushButton("Remove", controls);
    buttons->addWidget(add);
    buttons->addWidget(edit);
    buttons->addWidget(remove);
    row("Application rules", "The first matching rule runs when a window opens.", controls);
    page_->addWidget(list);
    bind("window_rules", "rules", [list, add, edit, remove](const QJsonValue& value) {
        const int row = list->currentRow();
        list->clear();
        for (const auto& entry : value.toArray()) {
            const auto rule = entry.toObject();
            list->addItem(rule.value("pattern").toString() + " · " + rule.value("match").toString());
        }
        list->setCurrentRow(qBound(-1, row, list->count() - 1));
        add->setEnabled(value.isArray() && list->count() < 48);
        edit->setEnabled(list->count() != 0);
        remove->setEnabled(list->count() != 0);
    });
    const auto editor = [this, list](bool existing) {
        auto rules = value("window_rules", "rules").toArray();
        const int index = list->currentRow();
        if (existing && (index < 0 || index >= rules.size())) return;
        const auto initial = existing ? rules.at(index).toObject() : QJsonObject{};
        QDialog dialog(this);
        dialog.setWindowTitle(existing ? "Edit window rule" : "Add window rule");
        auto* form = new QFormLayout(&dialog);
        const auto combo = [&dialog, form, &initial](const QString& label, const QString& key,
                        const QList<QPair<QString, QString>>& values) {
            auto* control = new QComboBox(&dialog);
            for (const auto& [title, data] : values) control->addItem(title, data);
            control->setCurrentIndex(qMax(0, control->findData(initial.value(key).toString())));
            form->addRow(label, control);
            return control;
        };
        auto* match = combo("Match window by", "match", {{"Wayland application ID", "app_id"},
                            {"XWayland class", "class"}, {"Title contains", "title"}});
        auto* pattern = new QLineEdit(initial.value("pattern").toString(), &dialog);
        pattern->setMaxLength(160);
        form->addRow("Match value", pattern);
        auto* placement = combo("Placement", "placement", {{"Default", "default"}, {"Floating", "floating"}, {"Tiled", "tiled"}});
        QList<QPair<QString, QString>> outputs{{"Current output", {}}};
        for (const auto& item : state_.value("outputs").toArray()) {
            const auto name = item.toObject().value("name").toString();
            outputs.emplaceBack(name, name);
        }
        const auto savedOutput = initial.value("output").toString();
        if (!savedOutput.isEmpty() && !outputs.contains({savedOutput, savedOutput}))
            outputs.emplaceBack(savedOutput, savedOutput);
        auto* output = combo("Output", "output", outputs);
        const auto spin = [&](const QString& label, const QString& key, int low, int high) {
            auto* control = new QSpinBox(&dialog);
            control->setRange(low, high);
            control->setValue(initial.value(key).toInt());
            form->addRow(label, control);
            return control;
        };
        auto* workspace = spin("Workspace (0 uses current)", "workspace", 0, 32);
        auto* width = spin("Floating width (0 uses default)", "width", 0, 16384);
        auto* height = spin("Floating height (0 uses default)", "height", 0, 16384);
        auto* position = new QCheckBox("Use a floating position", &dialog);
        position->setChecked(initial.contains("x") || initial.contains("y"));
        form->addRow(position);
        auto* x = spin("X position", "x", -32768, 32767);
        auto* y = spin("Y position", "y", -32768, 32767);
        x->setEnabled(position->isChecked());
        y->setEnabled(position->isChecked());
        QObject::connect(position, &QCheckBox::toggled, x, &QWidget::setEnabled);
        QObject::connect(position, &QCheckBox::toggled, y, &QWidget::setEnabled);
        auto* fullscreen = new QCheckBox("Start fullscreen", &dialog);
        fullscreen->setChecked(initial.value("fullscreen").toBool());
        form->addRow(fullscreen);
        auto* focus = new QCheckBox("Skip automatic focus", &dialog);
        focus->setChecked(initial.value("ignore_focus").toBool());
        form->addRow(focus);
        auto* actions = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
        form->addRow(actions);
        auto* save = actions->button(QDialogButtonBox::Save);
        save->setEnabled(!pattern->text().trimmed().isEmpty());
        connect(pattern, &QLineEdit::textChanged, save,
            [save](const QString& text) { save->setEnabled(!text.trimmed().isEmpty()); });
        connect(actions, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return;
        QJsonObject rule{{"match", match->currentData().toString()}, {"pattern", pattern->text().trimmed()},
            {"placement", placement->currentData().toString()}, {"output", output->currentData().toString()},
            {"workspace", workspace->value()}, {"width", width->value()}, {"height", height->value()},
            {"fullscreen", fullscreen->isChecked()}, {"ignore_focus", focus->isChecked()}};
        if (position->isChecked()) {
            rule.insert("x", x->value());
            rule.insert("y", y->value());
        }
        if (existing) rules.replace(index, rule);
        else rules.append(rule);
        change("window_rules", "rules", rules);
    };
    connect(add, &QPushButton::clicked, this, [editor] { editor(false); });
    connect(edit, &QPushButton::clicked, this, [editor] { editor(true); });
    connect(remove, &QPushButton::clicked, this, [this, list] {
        auto rules = value("window_rules", "rules").toArray();
        if (list->currentRow() < 0 || list->currentRow() >= rules.size()) return;
        rules.removeAt(list->currentRow());
        change("window_rules", "rules", rules);
    });
}

} // namespace silenwm
