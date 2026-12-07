#include "window.hpp"
#include "silenwm/shell/theme.hpp"

#include <QApplication>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("silen-settings");
    app.setDesktopFileName("silen-settings");
    app.setWindowIcon(silenwm::ShellTheme::logo());
    silenwm::SettingsWindow settings;
    settings.show();
    return app.exec();
}
