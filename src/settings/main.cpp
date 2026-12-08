#include "window.hpp"
#include "silenwm/shell/theme.hpp"
#include "silenwm/version.hpp"

#include <QApplication>
#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::cout << "Silen Settings " << silenwm::build::version << '\n';
        return 0;
    }
    QApplication app(argc, argv);
    app.setApplicationName("silen-settings");
    app.setApplicationVersion(QString::fromLatin1(silenwm::build::version));
    app.setDesktopFileName("silen-settings");
    app.setWindowIcon(silenwm::ShellTheme::logo());
    silenwm::SettingsWindow settings;
    settings.show();
    return app.exec();
}
