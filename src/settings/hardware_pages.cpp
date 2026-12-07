#include "window.hpp"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

namespace silenwm {

void SettingsWindow::displays() {
    auto* displays = new QComboBox(content_);
    row("Connected output", {}, displays);
    auto* info = new QLabel(content_);
    info->setProperty("detail", true);
    info->setWordWrap(true);
    info->setTextFormat(Qt::PlainText);
    page_->addWidget(info);
    auto* modes = new QComboBox(content_);
    row("Resolution and refresh rate", "Choose one of the modes advertised by this output.", modes);
    auto* scale = new QDoubleSpinBox(content_);
    scale->setRange(0.5, 4);
    scale->setDecimals(2);
    scale->setSingleStep(.25);
    row("Scale", {}, scale);
    auto* positions = new QWidget(content_);
    auto* positionsLayout = new QHBoxLayout(positions);
    positionsLayout->setContentsMargins(0, 0, 0, 0);
    auto* x = new QSpinBox(positions);
    auto* y = new QSpinBox(positions);
    for (auto* field : {x, y}) {
        field->setRange(-32768, 32767);
        positionsLayout->addWidget(field);
    }
    x->setPrefix("X ");
    y->setPrefix("Y ");
    row("Position", "Logical coordinates in the compositor output layout.", positions);
    auto* orientation = new QComboBox(content_);
    orientation->addItems({"Normal", "90°", "180°", "270°", "Flipped", "Flipped 90°", "Flipped 180°", "Flipped 270°"});
    row("Orientation", {}, orientation);
    auto* trial = new QPushButton("Test changes", content_);
    auto* confirm = new QPushButton("Keep changes", content_);
    auto* revert = new QPushButton("Revert", content_);
    trial->setProperty("primary", true);
    auto* buttons = new QWidget(content_);
    auto* controls = new QHBoxLayout(buttons);
    controls->setContentsMargins(0, 0, 0, 0);
    controls->addWidget(trial);
    controls->addWidget(confirm);
    controls->addWidget(revert);
    auto* message = new QLabel("Changes revert automatically after 15 seconds unless confirmed.", content_);
    message->setProperty("detail", true);
    message->setWordWrap(true);
    page_->addWidget(message);
    page_->addWidget(buttons, 0, Qt::AlignLeft);
    row("Primary and output enablement", "Primary designation and live output enable or disable are unsupported.");

    const auto refresh = [this, displays, info, modes, scale, x, y, orientation, trial, confirm, revert, message](bool load) {
        const auto outputs = state_.value("outputs").toArray();
        const auto pending = state_.value("display_trial").toString();
        QStringList names;
        for (const auto& item : outputs) names.append(item.toObject().value("name").toString());
        QStringList existing;
        for (int i = 0; i < displays->count(); ++i) existing.append(displays->itemText(i));
        if (names != existing) {
            const auto previous = displays->currentText();
            const QSignalBlocker block(displays);
            displays->clear();
            displays->addItems(names);
            displays->setCurrentIndex(qMax(0, displays->findText(previous)));
            load = true;
        }
        QJsonObject output;
        for (const auto& item : outputs) {
            if (item.toObject().value("name").toString() == displays->currentText()) {
                output = item.toObject();
                break;
            }
        }
        const bool editable = pending.isEmpty() && !output.isEmpty();
        const auto available = output.value("modes").toArray();
        modes->setEnabled(editable && !available.isEmpty());
        scale->setEnabled(editable);
        x->setEnabled(editable);
        y->setEnabled(editable);
        orientation->setEnabled(editable);
        trial->setEnabled(editable);
        confirm->setVisible(!pending.isEmpty());
        revert->setVisible(!pending.isEmpty());
        message->setText(pending.isEmpty() ? "Changes revert automatically after 15 seconds unless confirmed."
                                          : "Confirm these display settings before they revert.");
        const auto format = [](const QJsonObject& mode, const char* width, const char* height) {
            return QString("%1 × %2 · %3 Hz").arg(mode.value(width).toInt()).arg(mode.value(height).toInt())
                .arg(mode.value("refresh_mhz").toInt() / 1000.0, 0, 'f', 2);
        };
        info->setText(output.isEmpty() ? "No active output." : format(output, "pixel_width", "pixel_height"));
        if (!load || output.isEmpty()) return;
        modes->clear();
        modes->addItem(available.isEmpty() ? "Controlled by the backend" : "Keep current mode");
        for (const auto& item : available) {
            const auto mode = item.toObject();
            modes->addItem(format(mode, "width", "height"), mode);
        }
        scale->setValue(output.value("scale").toDouble(1));
        x->setValue(output.value("position_x").toInt());
        y->setValue(output.value("position_y").toInt());
        orientation->setCurrentIndex(output.value("transform").toInt());
    };
    livePage_ = [this, refresh, last = QJsonArray{}, pending = QString{}]() mutable {
        auto outputs = state_.value("outputs").toArray();
        // Window work-area changes are independent of display configuration.
        for (auto index = 0; index < outputs.size(); ++index) {
            auto output = outputs[index].toObject();
            for (const auto* key : {"x", "y", "width", "height", "focused", "active_workspace"}) output.remove(key);
            outputs[index] = output;
        }
        const auto next = state_.value("display_trial").toString();
        refresh(last != outputs || pending != next);
        pending = next;
        last = outputs;
    };
    connect(displays, &QComboBox::activated, this, [refresh] { refresh(true); });
    connect(trial, &QPushButton::clicked, this, [this, displays, modes, scale, x, y, orientation] {
        QJsonObject request{{"command", "try_display"}, {"output", displays->currentText()},
            {"scale", scale->value()}, {"x", x->value()}, {"y", y->value()}, {"transform", orientation->currentIndex()}};
        if (modes->currentIndex() > 0) request.insert("mode", modes->currentData().toJsonObject());
        send(request);
    });
    connect(confirm, &QPushButton::clicked, this, [this] { send({{"command", "confirm_display"}}); });
    connect(revert, &QPushButton::clicked, this, [this] { send({{"command", "revert_display"}}); });
}

void SettingsWindow::inputDevices() {
    const auto pointers = state_.value("pointers").toArray();
    const auto has = [pointers](const char* feature) {
        for (const auto& device : pointers) if (device.toObject().value(feature).toBool()) return true;
        return false;
    };
    if (pointers.isEmpty()) row("Pointer devices", "This session has no detected libinput pointer or touchpad.");
    for (const auto& device : pointers) row(device.toObject().value("name").toString(), "libinput device");
    if (has("speed")) {
        auto* speed = new QDoubleSpinBox(content_);
        speed->setRange(-1, 1);
        speed->setDecimals(2);
        speed->setSingleStep(.1);
        speed->setKeyboardTracking(false);
        row("Pointer speed", {}, speed);
        bind("mouse", "sensitivity", [speed](const QJsonValue& value) {
            const QSignalBlocker blocker(speed);
            speed->setEnabled(value.isDouble());
            speed->setValue(value.toDouble());
        });
        connect(speed, &QDoubleSpinBox::valueChanged, this, [this](double value) { change("mouse", "sensitivity", value); });
    }
    if (has("flat") || has("adaptive")) {
        QList<QPair<QString, QString>> options{{"Device default", "default"}};
        if (has("flat")) options.emplaceBack("Flat", "flat");
        if (has("adaptive")) options.emplaceBack("Adaptive", "adaptive");
        select("Acceleration profile", {}, "mouse", "acceleration_profile", options);
    }
    if (has("natural")) toggle("Natural scrolling", {}, "mouse", "natural_scrolling");
    if (has("tap")) toggle("Tap to click", {}, "mouse", "tap_to_click");
    if (has("enable")) toggle("Touchpad enabled", "A keyboard or another pointing device can re-enable it.", "mouse", "touchpad_enabled");
    if (has("left_handed")) toggle("Left-handed mode", {}, "mouse", "left_handed");
}

} // namespace silenwm
