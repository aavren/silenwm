#include "window.hpp"

#include <QComboBox>
#include <QCheckBox>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <cmath>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

namespace silenwm {

namespace {

class MonitorArrangement : public QWidget {
public:
    using Move = std::function<void(const QString&, QPoint)>;
    MonitorArrangement(Move select, Move move, QWidget* parent)
        : QWidget(parent), select_(std::move(select)), move_(std::move(move)) {
        setMinimumHeight(155);
        setAccessibleName("Monitor arrangement");
    }
    void updateOutputs(const QJsonArray& outputs, const QString& selection, QPoint position, bool busy) {
        if (outputs != outputs_) {
            outputs_ = outputs;
            bounds_ = {};
            for (const auto& item : outputs_) bounds_ |= geometry(item.toObject());
        }
        selected_ = selection;
        requested_ = position;
        busy_ = busy;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (bounds_.isEmpty()) return;
        const auto colors = palette();
        painter.setPen(colors.color(QPalette::Mid));
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
        for (const auto& item : outputs_) {
            const auto output = item.toObject();
            const auto name = output.value("name").toString();
            const auto r = box(output);
            const bool active = name == selected_;
            painter.setBrush(colors.color(active ? QPalette::Highlight : QPalette::Button));
            painter.setPen(colors.color(active ? QPalette::Text : QPalette::Mid));
            painter.drawRect(r);
            painter.setPen(colors.color(QPalette::Text));
            painter.drawText(r, Qt::AlignCenter, name);
        }
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (busy_ || event->button() != Qt::LeftButton) return;
        for (const auto& item : outputs_) {
            const auto output = item.toObject();
            if (!box(output).contains(event->position())) continue;
            const auto name = output.value("name").toString();
            select_(name, {});
            drag_ = name;
            start_ = event->position();
            initial_ = requested_;
            return;
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (drag_.isEmpty() || !(event->buttons() & Qt::LeftButton)) return;
        const auto distance = (event->position() - start_) / scale();
        move_(drag_, initial_ + distance.toPoint());
    }
    void mouseReleaseEvent(QMouseEvent*) override { drag_.clear(); }

private:
    static QRect geometry(const QJsonObject& item) {
        return {item.value("position_x").toInt(), item.value("position_y").toInt(),
                item.value("logical_width").toInt(), item.value("logical_height").toInt()};
    }
    qreal scale() const {
        return std::max(.001, std::min((width() - 36.) / std::max(1, bounds_.width()),
                                       (height() - 32.) / std::max(1, bounds_.height())));
    }
    QRectF box(const QJsonObject& item) const {
        auto g = geometry(item);
        if (item.value("name").toString() == selected_) g.moveTopLeft(requested_);
        const auto factor = scale();
        return {18 + (g.x() - bounds_.x()) * factor, 16 + (g.y() - bounds_.y()) * factor,
                g.width() * factor, g.height() * factor};
    }
    Move select_, move_;
    QJsonArray outputs_;
    QRect bounds_;
    QString selected_, drag_;
    QPoint requested_, initial_;
    QPointF start_;
    bool busy_ = false;
};

} // namespace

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
    auto* adaptive = new QCheckBox(content_);
    auto* adaptiveRow = row("Adaptive sync", "Available when the display backend reports variable refresh support.", adaptive);
    auto* scale = new QDoubleSpinBox(content_);
    scale->setRange(0.5, 4);
    scale->setDecimals(3);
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
    auto* identify = new QPushButton("Identify displays", content_);
    row("Output identification", "Show each connector name briefly on its output.", identify);
    connect(identify, &QPushButton::clicked, this, [this] { send({{"command", "identify_outputs"}}); });
    auto* monitor = new MonitorArrangement([displays](const QString& name, QPoint) {
        const auto index = displays->findText(name);
        if (index >= 0 && index != displays->currentIndex()) {
            displays->setCurrentIndex(index);
            emit displays->activated(index);
        }
    }, [x, y](const QString&, QPoint point) {
        x->setValue(point.x());
        y->setValue(point.y());
    }, content_);
    page_->insertWidget(4, monitor);
    page_->insertSpacing(5, 12);
    const auto draft = [this, monitor, x, y, displays] {
        monitor->updateOutputs(state_.value("outputs").toArray(), displays->currentText(),
                               {x->value(), y->value()}, !state_.value("display_trial").toString().isEmpty());
    };
    connect(x, &QSpinBox::valueChanged, this, draft);
    connect(y, &QSpinBox::valueChanged, this, draft);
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

    const auto refresh = [this, displays, info, modes, scale, x, y, orientation, trial, confirm, revert, message, adaptive, adaptiveRow, identify, draft](bool load) {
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
        adaptiveRow->setVisible(output.value("adaptive_sync_supported").toBool());
        adaptive->setEnabled(editable);
        identify->setEnabled(!outputs.isEmpty());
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
                .arg(mode.value("refresh_mhz").toInt() / 1000.0, 0, 'f', 3);
        };
        QString description = format(output, "pixel_width", "pixel_height");
        const auto model = (output.value("make").toString() + ' ' + output.value("model").toString()).simplified();
        if (!model.isEmpty()) description.prepend(model + " · ");
        if (output.value("physical_width").toInt() > 0) description += QString(" · %1 × %2 mm")
            .arg(output.value("physical_width").toInt()).arg(output.value("physical_height").toInt());
        info->setText(output.isEmpty() ? "No active output." : description);
        if (!load || output.isEmpty()) { draft(); return; }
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
        adaptive->setChecked(output.value("adaptive_sync").toBool());
        draft();
    };
    livePage_ = [this, refresh, last = QJsonArray{}, pending = QString{}, dialog = QPointer<QMessageBox>{}]() mutable {
        auto outputs = state_.value("outputs").toArray();
        // Window work-area changes are independent of display configuration.
        for (auto index = 0; index < outputs.size(); ++index) {
            auto output = outputs[index].toObject();
            for (const auto* key : {"x", "y", "width", "height", "focused", "active_workspace"}) output.remove(key);
            outputs[index] = output;
        }
        const auto next = state_.value("display_trial").toString();
        refresh(last != outputs || pending != next);
        if (!next.isEmpty() && pending.isEmpty() && !dialog) {
            dialog = new QMessageBox(QMessageBox::Question, "Confirm display changes",
                "Keep these display settings? They will revert automatically after 15 seconds.",
                QMessageBox::Yes | QMessageBox::Cancel, content_);
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->setDefaultButton(QMessageBox::Cancel);
            connect(dialog, &QMessageBox::finished, this, [this](int choice) {
                if (!state_.value("display_trial").toString().isEmpty())
                    send({{"command", choice == QMessageBox::Yes ? "confirm_display" : "revert_display"}});
            });
            dialog->open();
        } else if (next.isEmpty() && dialog) dialog->close();
        pending = next;
        last = outputs;
    };
    connect(displays, &QComboBox::activated, this, [refresh] { refresh(true); });
    connect(trial, &QPushButton::clicked, this, [this, displays, modes, scale, x, y, orientation, adaptive, adaptiveRow] {
        QJsonObject request{{"command", "try_display"}, {"output", displays->currentText()},
            {"scale", scale->value()}, {"x", x->value()}, {"y", y->value()}, {"transform", orientation->currentIndex()}};
        if (modes->currentIndex() > 0) request.insert("mode", modes->currentData().toJsonObject());
        if (adaptiveRow->isVisible()) request.insert("adaptive_sync", adaptive->isChecked());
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
    QList<QLabel*> runtimeLabels;
    for (const auto& device : pointers) {
        auto* runtime = new QLabel(content_);
        runtime->setTextFormat(Qt::PlainText);
        runtime->setWordWrap(true);
        row(device.toObject().value("name").toString(), {}, runtime);
        runtimeLabels.append(runtime);
    }
    livePage_ = [this, runtimeLabels] {
        const auto devices = state_.value("pointer_state").toArray();
        for (qsizetype i = 0; i < runtimeLabels.size(); ++i) {
            const auto device = devices.at(i).toObject();
            const auto profile = device.value("acceleration_profile").toString("unavailable");
            QStringList status{QStringLiteral("Active profile: %1").arg(profile)};
            if (device.value("sensitivity").isDouble())
                status.append(QStringLiteral("Speed %1").arg(device.value("sensitivity").toDouble(), 0, 'f', 2));
            if (device.value("touchpad_enabled").isBool())
                status.append(device.value("touchpad_enabled").toBool() ? "Enabled" : "Disabled");
            runtimeLabels.at(i)->setText(status.join(" · "));
        }
    };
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
    if (has("tap")) {
        toggle("Tap to click", {}, "mouse", "tap_to_click");
        toggle("Tap and drag", {}, "mouse", "tap_drag");
    }
    if (has("dwt")) toggle("Disable touchpad while typing", {}, "mouse", "disable_while_typing");
    if (has("middle")) toggle("Middle-button emulation", {}, "mouse", "middle_emulation");
    if (has("edge") || has("two-finger") || has("button")) {
        QList<QPair<QString, QString>> choices{{"Device default", "default"}, {"None", "none"}};
        if (has("edge")) choices.emplaceBack("Edge", "edge");
        if (has("two-finger")) choices.emplaceBack("Two fingers", "two-finger");
        if (has("button")) choices.emplaceBack("Scroll button", "button");
        select("Scroll method", {}, "mouse", "scroll_method", choices);
    }
    if (has("enable") && has("can_disable"))
        toggle("Touchpad enabled", "The touchpad recovers if the other pointing device disconnects.", "mouse", "touchpad_enabled");
    else if (has("enable")) row("Touchpad availability", "Connect another pointing device to disable the touchpad safely.");
    if (has("left_handed")) toggle("Left-handed mode", {}, "mouse", "left_handed");
}

} // namespace silenwm
