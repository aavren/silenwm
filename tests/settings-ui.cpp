#include "window.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QThread>

#include <functional>
#include <iostream>

namespace {

bool waitFor(const std::function<bool()>& ready) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 3500) {
        QCoreApplication::processEvents();
        if (ready()) return true;
        QThread::msleep(10);
    }
    return false;
}

template <class Control>
Control* named(QWidget& window, const QString& name) {
    for (auto* control : window.findChildren<Control*>()) {
        if (control->accessibleName() == name) return control;
    }
    return nullptr;
}

bool selectPage(QWidget& window, const QString& title) {
    auto* navigation = window.findChild<QListWidget*>();
    if (!navigation) return false;
    const auto item = navigation->findItems(title, Qt::MatchExactly);
    if (item.isEmpty()) return false;
    navigation->setCurrentItem(item.front());
    return true;
}

bool exercise(silenwm::SettingsWindow& window) {
    if (!selectPage(window, "Panel and dock")) return false;
    auto* panel = named<QSpinBox>(window, "Panel height");
    if (!panel || !waitFor([panel] { return panel->isEnabled(); })) {
        std::cerr << "Panel height did not synchronize with the running compositor\n";
        return false;
    }
    panel->setValue(33);

    if (!selectPage(window, "Screenshots")) return false;
    auto* clipboard = named<QCheckBox>(window, "Copy PNG to clipboard");
    if (!clipboard || !clipboard->isChecked()) return false;
    clipboard->setChecked(false);
    if (!waitFor([clipboard] { return clipboard->isChecked(); })) {
        std::cerr << "Rejected screenshot preference did not restore the graphical control\n";
        return false;
    }
    if (!selectPage(window, "Default apps")) return false;
    auto* terminal = named<QComboBox>(window, "Terminal");
    auto* editor = named<QComboBox>(window, "Text editor");
    if (!terminal || !editor || !waitFor([editor] { return editor->isEnabled(); })) return false;
    terminal->setCurrentIndex(terminal->findData("foot"));
    if (terminal->currentIndex() < 0) return false;
    QMetaObject::invokeMethod(terminal, "activated", Q_ARG(int, terminal->currentIndex()));
    editor->setCurrentIndex(editor->findData("silen-test-editor.desktop"));
    if (editor->currentIndex() < 0) return false;
    QMetaObject::invokeMethod(editor, "activated", Q_ARG(int, editor->currentIndex()));
    if (!waitFor([editor] { return editor->isEnabled(); })) return false;
    if (!selectPage(window, "About")) return false;
    for (auto* button : window.findChildren<QPushButton*>()) {
        if (button->text() != "Copy System Information") continue;
        button->click();
        const auto report = QApplication::clipboard()->text();
        return report.startsWith("SilenWM 1.0.0") && report.contains("Pixman") &&
            report.contains("wlr-screencopy") && !report.contains(qEnvironmentVariable("SILENWM_SOCKET"));
    }
    return false;
}

} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    silenwm::SettingsWindow window;
    window.show();
    if (exercise(window)) return 0;
    std::cerr << "Settings control or About diagnostics check failed\n";
    return 1;
}
