#include "window.hpp"
#include "silenwm/shell/theme.hpp"
#include "silenwm/version.hpp"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace silenwm {
namespace {

QString systemField(const QString& path, const QByteArray& key) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    while (!file.atEnd()) {
        const auto parts = file.readLine().split(':');
        if (parts.size() >= 2 && parts.front().trimmed() == key)
            return QString::fromUtf8(parts[1].trimmed());
    }
    return {};
}

QStringList systemHardware() {
    auto cpu = systemField("/proc/cpuinfo", "model name");
    if (cpu.isEmpty()) cpu = systemField("/proc/cpuinfo", "Hardware");
    const auto memory = systemField("/proc/meminfo", "MemTotal");
    QStringList graphics;
    const QDir drm("/sys/class/drm");
    const QRegularExpression cardName("^card[0-9]+$");
    for (const auto& card : drm.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!cardName.match(card).hasMatch()) continue;
        QFile device(drm.filePath(card + "/device/uevent"));
        if (!device.open(QIODevice::ReadOnly)) continue;
        QStringList identity;
        for (const auto& line : device.readAll().split('\n'))
            if (line.startsWith("DRIVER=") || line.startsWith("PCI_ID="))
                identity.append(QString::fromUtf8(line.mid(line.indexOf('=') + 1)));
        if (!identity.isEmpty()) graphics.append(identity.join(" · "));
    }

    // Only the GPU model names are retained from lspci. Slot addresses and other devices are excluded.
    const auto lspci = QStandardPaths::findExecutable("lspci");
    if (!lspci.isEmpty()) {
        QProcess process;
        process.start(lspci, {"-mm", "-nn"});
        if (process.waitForFinished(1500) && process.exitCode() == 0) {
            QStringList models;
            const QRegularExpression gpuClass("\\[03[0-9A-Fa-f]{2}\\]$");
            for (const auto& line : process.readAllStandardOutput().split('\n')) {
                const auto fields = QProcess::splitCommand(QString::fromUtf8(line));
                if (fields.size() >= 4 && gpuClass.match(fields[1]).hasMatch())
                    models.append(fields[2] + ' ' + fields[3]);
            }
            if (!models.isEmpty()) graphics = models;
        } else if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished();
        }
    }
    return {cpu, graphics.join(", "), memory};
}

QString available(const QString& value) {
    return value.isEmpty() ? QStringLiteral("Unavailable") : value;
}

} // namespace

void SettingsWindow::about() {
    auto* logo = new QLabel(content_);
    logo->setPixmap(ShellTheme::logo().pixmap(38, 38));
    auto* name = new QLabel("SilenWM", content_);
    auto titleFont = name->font();
    titleFont.setPixelSize(36);
    titleFont.setWeight(QFont::DemiBold);
    name->setFont(titleFont);
    auto* version = new QLabel(QString("Version %1").arg(QString::fromLatin1(build::version)), content_);
    version->setProperty("detail", true);
    auto* heading = new QHBoxLayout;
    heading->setSpacing(13);
    heading->addWidget(logo);
    heading->addWidget(name);
    heading->addWidget(version, 0, Qt::AlignBottom);
    heading->addStretch();
    page_->addLayout(heading);
    page_->addSpacing(7);
    auto* summary = new QLabel("An independent, lightweight Wayland compositor and integrated desktop shell.", content_);
    summary->setWordWrap(true);
    summary->setProperty("detail", true);
    page_->addWidget(summary);

    QList<QPair<QString, QLabel*>> reportRows;
    const auto field = [&](const QString& name, const QString& value = {}) {
        auto* label = new QLabel(available(value), content_);
        label->setProperty("detail", true);
        label->setTextFormat(Qt::PlainText);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        label->setWordWrap(true);
        label->setMaximumWidth(360);
        row(name, {}, label);
        reportRows.append({name, label});
        return label;
    };
    const auto section = [this](const QString& title) {
        page_->addSpacing(23);
        auto* label = new QLabel(title, content_);
        auto font = label->font();
        font.setPixelSize(17);
        font.setWeight(QFont::DemiBold);
        label->setFont(font);
        page_->addWidget(label);
        page_->addSpacing(8);
    };
    section("System");
    field("Operating system", QSysInfo::kernelType() == "linux" ? QStringLiteral("Linux") : QSysInfo::kernelType());
    field("Distribution", QSysInfo::prettyProductName());
    field("Kernel", QSysInfo::kernelVersion());
    field("Architecture", QSysInfo::currentCpuArchitecture());
    auto* cpu = field("Processor", "Collecting…");
    auto* gpu = field("Graphics", "Collecting…");
    auto* memory = field("Installed memory", "Collecting…");
    auto* monitors = field("Connected monitors");

    section("Desktop session");
    auto* runningVersion = field("Running compositor");
    auto* buildType = field("Build type", QString::fromLatin1(build::type));
    auto* revision = field("Git revision", QString::fromLatin1(build::revision));
    auto* backend = field("Wayland backend");
    auto* renderer = field("Renderer");
    auto* wlroots = field("wlroots");
    field("Qt", QString::fromLatin1(qVersion()));
    auto* xwayland = field("XWayland");
    field("Nocturne", QStandardPaths::findExecutable("nocturne-launcher").isEmpty() ? "Unavailable" : "Installed");
    auto* audio = field("Audio backend", "Checking…");
    auto* capture = field("Compositor capture protocols");
    auto* portal = field("Screen sharing portal", "Checking…");

    livePage_ = [this, monitors, runningVersion, buildType, revision, backend, renderer, wlroots, xwayland, capture] {
        QStringList connected;
        for (const auto& value : state_.value("outputs").toArray()) {
            const auto output = value.toObject();
            auto display = QString("%1 · %2 × %3").arg(output.value("name").toString())
                .arg(output.value("pixel_width").toInt()).arg(output.value("pixel_height").toInt());
            if (const int refresh = output.value("refresh_mhz").toInt(); refresh > 0)
                display += QString(" · %1 Hz").arg(refresh / 1000.0, 0, 'f', refresh % 1000 == 0 ? 0 : 2);
            connected.append(display);
        }
        monitors->setText(available(connected.join("\n")));
        runningVersion->setText(available(state_.value("version").toString()));
        buildType->setText(available(state_.value("build_type").toString(QString::fromLatin1(build::type))));
        revision->setText(available(state_.value("revision").toString(QString::fromLatin1(build::revision))));
        backend->setText(available(state_.value("backend").toString()));
        renderer->setText(available(state_.value("renderer").toString()));
        wlroots->setText(available(state_.value("wlroots").toString()));
        const auto x11 = state_.value("xwayland");
        xwayland->setText(x11.isBool() ? (x11.toBool() ? "Enabled" : "Disabled") : "Unavailable");
        QStringList protocols;
        if (state_.value("screencopy").toBool()) protocols << "wlr-screencopy";
        if (state_.value("image_copy_capture").toBool()) protocols << "ext-image-copy-capture";
        capture->setText(available(protocols.join(", ")));
    };

    auto* hardware = new QFutureWatcher<QStringList>(content_);
    connect(hardware, &QFutureWatcher<QStringList>::finished, content_, [hardware, cpu, gpu, memory] {
        const auto devices = hardware->result();
        cpu->setText(available(devices.value(0)));
        gpu->setText(available(devices.value(1)));
        memory->setText(available(devices.value(2)));
        hardware->deleteLater();
    });
    hardware->setFuture(QtConcurrent::run(systemHardware));
    const auto pactl = QStandardPaths::findExecutable("pactl");
    if (!pactl.isEmpty()) {
        auto* process = new QProcess(content_);
        connect(process, &QProcess::finished, audio, [process, audio](int code, QProcess::ExitStatus exit) {
            const auto data = QJsonDocument::fromJson(process->readAllStandardOutput()).object();
            audio->setText(available(code == 0 && exit == QProcess::NormalExit
                ? data.value("server_name").toString() : QString{}));
            process->deleteLater();
        });
        connect(process, &QProcess::errorOccurred, audio, [process, audio](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                audio->setText("Unavailable");
                process->deleteLater();
            }
        });
        QTimer::singleShot(3000, process, [process] {
            if (process->state() != QProcess::NotRunning) process->kill();
        });
        process->start(pactl, {"--format=json", "info"});
    } else audio->setText("Unavailable");

    auto request = QDBusMessage::createMethodCall("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
        "org.freedesktop.DBus.Properties", "Get");
    request << QStringLiteral("org.freedesktop.portal.ScreenCast") << QStringLiteral("AvailableSourceTypes");
    auto* reply = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request, 3000), portal);
    connect(reply, &QDBusPendingCallWatcher::finished, portal, [portal](QDBusPendingCallWatcher* watcher) {
        const QDBusPendingReply<QDBusVariant> answer = *watcher;
        const bool monitors = !answer.isError() && (answer.value().variant().toUInt() & 1);
        portal->setText(monitors ? "Monitor capture offered" : "Unavailable");
        watcher->deleteLater();
    });

    section("Project");
    auto* links = new QLabel("<a href=\"https://silenlinux.org\">Silen Linux</a> &nbsp; "
        "<a href=\"https://github.com/aavren/silenwm\">Source</a> &nbsp; "
        "<a href=\"https://github.com/aavren/silenwm/issues\">Issues</a> &nbsp; "
        "<a href=\"https://github.com/aavren/silenwm/tree/master/docs\">Documentation</a> &nbsp; "
        "<a href=\"https://github.com/aavren/nocturne-launcher\">Nocturne</a>", content_);
    links->setOpenExternalLinks(true);
    links->setWordWrap(true);
    row("Project resources", {}, links);
    field("SilenWM license", "Undeclared in this checkout");

    page_->addSpacing(16);
    auto* copy = new QPushButton("Copy System Information", content_);
    page_->addWidget(copy, 0, Qt::AlignLeft);
    connect(copy, &QPushButton::clicked, this, [this, reportRows] {
        QStringList lines{"SilenWM " + QString::fromLatin1(build::version) + " system report"};
        for (const auto& [label, value] : reportRows) {
            auto text = value->text();
            lines.append(label + "  " + text.replace('\n', " / "));
        }
        QGuiApplication::clipboard()->setText(lines.join('\n'));
        status("System information copied.");
    });
}

} // namespace silenwm
