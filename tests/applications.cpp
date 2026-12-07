#include "silenwm/shell/applications.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>

#include <cstdlib>
#include <iostream>

using namespace Qt::StringLiterals;

namespace {

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

void write(const QString& path, const QByteArray& contents) {
    QFile file(path);
    check(file.open(QIODevice::WriteOnly), "desktop entry fixture could not be opened");
    check(file.write(contents) == contents.size(), "desktop entry fixture could not be written");
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
    qputenv("XDG_CURRENT_DESKTOP", "SilenWM");
    QTemporaryDir user, system;
    check(user.isValid() && system.isValid(), "temporary desktop entry roots did not open");

    write(system.filePath(u"term.desktop"_s),
          "[Desktop Entry]\nType=Application\nName=Console\nName[de]=Konsole\n"
          "Exec=term %U\nIcon=terminal\nStartupWMClass=MyTerminal\nKeywords=code;terminal;\nTerminal=true\n");
    write(user.filePath(u"masked.desktop"_s), "[Desktop Entry]\nHidden=true\n");
    write(system.filePath(u"masked.desktop"_s),
          "[Desktop Entry]\nType=Application\nName=Hidden system app\nExec=hidden\n");
    write(system.filePath(u"other.desktop"_s),
          "[Desktop Entry]\nType=Application\nName=Other\nExec=other\nOnlyShowIn=OtherDesktop;\n");
    write(system.filePath(u"missing.desktop"_s),
          "[Desktop Entry]\nType=Application\nName=Missing\nExec=missing\nTryExec=/no/such/application\n");
    write(system.filePath(u"nodisplay.desktop"_s),
          "[Desktop Entry]\nType=Application\nName=NoDisplay\nExec=sample\nNoDisplay=true\n");
    check(QDir(system.path()).mkpath(u"vendor"_s), "nested applications directory could not be made");
    write(system.filePath(u"vendor/photo.desktop"_s),
          "[Desktop Entry]\nType=Application\nName=Photo\\sViewer\nExec=photo\nOnlyShowIn=SilenWM;\n"
          "Comment=Preview images\n[Desktop Action Edit]\nName=Wrong name\n");

    const silenwm::Applications catalogue({user.path(), system.path()});
    check(catalogue.entries().size() == 2, "desktop entry visibility or masking failed");
    const auto* term = catalogue.forWindow(u"MyTerminal"_s);
    check(term && term->name == u"Konsole"_s && term->icon == u"terminal"_s && term->kind == u"Terminal"_s,
          "desktop entry localization, icon or window matching failed");
    const auto* photo = catalogue.forWindow(u"vendor-photo.desktop"_s);
    check(photo && photo->name == u"Photo Viewer"_s, "nested desktop ID or escaping was wrong");
    const auto matches = catalogue.search(u"PREVIEW photo"_s);
    check(matches.size() == 1 && catalogue.entries().at(matches.first()).id == u"vendor-photo"_s,
          "case-insensitive multiword search failed");
    check(catalogue.search(u"not here"_s).isEmpty(), "search unexpectedly matched an entry");
    const auto fuzzy = catalogue.search(u"knsl"_s);
    check(fuzzy.size() == 1 && catalogue.entries().at(fuzzy.first()).id == u"term"_s,
          "Nocturne-style search should match nonconsecutive letters in a name");
    const QHash<QString, int> usage{{u"vendor-photo"_s, 8}};
    check(catalogue.entries().at(catalogue.search({}, usage).first()).id == u"vendor-photo"_s,
          "previous launches should influence the suggested apps");
    check(catalogue.entries().at(catalogue.search(u"kon"_s, usage).first()).id == u"term"_s,
          "a name prefix should outrank usage");

    if (!QStandardPaths::findExecutable(u"gio"_s).isEmpty() &&
        !QStandardPaths::findExecutable(u"touch"_s).isEmpty()) {
        const auto marker = user.filePath(u"launched"_s);
        const auto desktop = user.filePath(u"launch.desktop"_s);
        write(desktop, "[Desktop Entry]\nType=Application\nName=Launch test\nExec=touch \"" +
                       marker.toUtf8() + "\"\n");
        const silenwm::Applications launchCatalogue({user.path()});
        check(launchCatalogue.entries().size() == 1, "launch entry was not discovered");
        QProcess process;
        check(silenwm::Applications::launch(process, launchCatalogue.entries().first()),
              "could not start desktop entry activation");
        check(process.waitForFinished(4000) && process.exitStatus() == QProcess::NormalExit &&
              process.exitCode() == 0, "gio did not activate the desktop entry");
        for (int attempt = 0; attempt < 40 && !QFile::exists(marker); ++attempt) QThread::msleep(25);
        check(QFile::exists(marker), "desktop entry command did not run");
    }

    qputenv("XDG_DATA_HOME", user.path().toUtf8());
    qputenv("XDG_DATA_DIRS", system.path().toUtf8());
    const auto exports = u"flatpak/exports/share/applications"_s;
    check(QDir(user.path()).mkpath(exports), "Flatpak export directory could not be made");
    write(user.filePath(exports + u"/org.example.Flatpak.desktop"_s),
          "[Desktop Entry]\nType=Application\nName=Flatpak export\nExec=flatpak run org.example.Flatpak\n"
          "GenericName=Sample application\n");
    const silenwm::Applications installed;
    const auto* exported = installed.byId(u"org.example.Flatpak.desktop"_s);
    check(exported && exported->description == u"Sample application"_s && exported->kind == u"Flatpak"_s,
          "the launcher did not discover and describe a Flatpak export without XDG registration");
}
