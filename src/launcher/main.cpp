#include "silenwm/common/config.hpp"
#include "silenwm/common/logging.hpp"
#include "silenwm/shell/applications.hpp"
#include "silenwm/shell/layer_window.hpp"
#include "silenwm/shell/theme.hpp"
#include "silenwm/shell/ipc_client.hpp"
#include "silenwm/shell/windows.hpp"

#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QLockFile>
#include <QPainter>
#include <QProcess>
#include <QSettings>
#include <QTextBoundaryFinder>
#include <QTextStream>

#include <algorithm>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace silenwm {
namespace {

namespace Metrics = ShellMetrics::Launcher;
using Text = ShellTheme::Text;

qreal centerY(const QRect& rect) { return rect.y() + rect.height() / 2.; }

struct Result {
    QString name;
    QString detail;
    QString icon;
    QString kind;
    qint64 window = 0;
    const ApplicationEntry* app = nullptr;
};

QString usagePath() {
    const auto state = qEnvironmentVariable("XDG_STATE_HOME");
    const auto base = QDir::isAbsolutePath(state) ? state : QDir::homePath() + QStringLiteral("/.local/state");
    return base + QStringLiteral("/silenwm/launcher-usage.ini");
}

class Launcher {
public:
    explicit Launcher(const Config& config)
        : theme_(config.appearance, config.animations.shell),
          history_(usagePath(), QSettings::IniFormat),
          window_({LayerWindow::Role::Launcher, Qt::TopEdge, 0, {}, Metrics::contentSize(0), 0, 0, 0,
                   false, theme_.animate},
                  {[this](QPainter& p, QSize size) { paint(p, size); },
                   [this](QPointF p) { click(p); },
                   [this](double delta) { if (delta != 0) moveSelection(delta > 0 ? 1 : -1); },
                   [this](uint32_t key, const QString& text, bool ctrl) { keyPress(key, text, ctrl); },
                   [this](QPointF p) { updateHover(p); }}),
          ipc_({}, [this](const QJsonObject& state) { updateWindows(state); },
                 [this](const QJsonObject& reply) {
              focusing_ = false;
              if (reply.value(QStringLiteral("ok")).toBool()) close();
              else showError(reply.value(QStringLiteral("error")).toString());
          }),
          hover_(theme_.animate, [this] { window_.redraw(); }) {
        for (const auto& id : history_.childKeys()) usage_.insert(id, history_.value(id).toInt());
        QObject::connect(&process_, &QProcess::errorOccurred, &process_, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                pendingApp_.clear();
                showError(process_.errorString());
            }
        });
        QObject::connect(&process_, &QProcess::finished, &process_,
                         [this](int code, QProcess::ExitStatus status) {
            if (code == 0 && status == QProcess::NormalExit) {
                if (!pendingApp_.isEmpty()) {
                    auto& count = usage_[pendingApp_];
                    count = std::clamp(count, 0, 19) + 1;
                    history_.setValue(pendingApp_, count);
                    history_.sync();
                }
                close();
                return;
            }
            pendingApp_.clear();
            const auto error = QString::fromUtf8(process_.readAllStandardError()).simplified();
            showError(error.isEmpty() ? QStringLiteral("Could not open the application") : error);
        });
    }

    bool start() {
        if (!window_.start()) return false;
        refreshMatches();
        ipc_.start();
        return true;
    }

private:
    void close() {
        window_.fadeOut([] { QCoreApplication::quit(); });
    }

    void paint(QPainter& painter, QSize size) {
        const QRect bounds(QPoint(), size);
        theme_.frame(painter, bounds);
        painter.setClipRect(bounds);
        const int edge = Metrics::edge;
        const int width = std::max(0, size.width() - 2 * edge);
        const QRect search(edge, edge, width, Metrics::search);
        const QRect field = search.adjusted(Metrics::rowInset, 0, -Metrics::rowInset, 0);
        painter.setFont(theme_.font(Text::Search));
        const auto textArea = field.adjusted(Metrics::searchIcon + Metrics::rowInset, 0, 0, 0);
        const int typedWidth = painter.fontMetrics().horizontalAdvance(query_.left(cursor_));
        const int offset = std::max(0, typedWidth - textArea.width() + 2);
        painter.setPen(QPen(theme_.accent, 1.5, Qt::SolidLine, Qt::RoundCap));
        painter.setBrush(Qt::NoBrush);
        const auto glyph = QPointF(field.left() + Metrics::searchIcon / 2. - 1., centerY(field) - 1.);
        painter.drawEllipse(glyph, 5., 5.);
        painter.drawLine(glyph + QPointF(3.6, 3.6), glyph + QPointF(7., 7.));
        painter.save();
        painter.setClipRect(textArea);
        if (selectAll_ && !query_.isEmpty())
            painter.fillRect(textArea.adjusted(-offset, 5, 0, -5), theme_.selected);
        painter.setPen(query_.isEmpty() ? theme_.muted : theme_.text);
        painter.drawText(textArea.translated(-offset, 0), Qt::AlignVCenter,
                         query_.isEmpty() ? QStringLiteral("Search apps and windows") : query_);
        if (!selectAll_ && !query_.isEmpty()) {
            const int x = textArea.left() + typedWidth - offset;
            painter.drawLine(x, search.top() + 13, x, search.bottom() - 12);
        }
        painter.restore();

        painter.setPen(theme_.outline);
        painter.drawLine(search.bottomLeft(), search.bottomRight());
        const int top = search.bottom() + 1 + Metrics::listGap;
        const int bottom = size.height() - edge - Metrics::footer;
        const int errorHeight = error_.isEmpty() ? 0 : Metrics::errorLine;
        rows_ = std::clamp((bottom - top - errorHeight) / Metrics::row, 0, Metrics::maxRows);
        results_ = QRect(edge, top, width, rows_ * Metrics::row);
        keepSelectionVisible();
        const int count = static_cast<int>(matches_.size());
        painter.setFont(theme_.font(Text::Body));
        for (int i = first_; i < std::min(count, first_ + rows_); ++i) {
            const QRect rect(results_.x(), results_.y() + (i - first_) * Metrics::row, width, Metrics::row);
            const auto control = rect.adjusted(0, 1, 0, -1);
            theme_.control(painter, control, hover_.amount(QString::number(i)), i == selected_);
            if (i == selected_) {
                const QRectF marker(control.left() + 1., centerY(control) - 9., 2., 18.);
                painter.setPen(Qt::NoPen);
                painter.setBrush(theme_.accent);
                painter.drawRoundedRect(marker, 1., 1.);
            }
            const auto& result = matches_.at(i);
            auto label = rect.adjusted(Metrics::rowInset, 0, -Metrics::rowInset, 0);
            const auto icon = iconFor(result.icon, painter.device()->devicePixelRatio());
            const QRect iconRect(label.x(), rect.y() + (rect.height() - Metrics::icon) / 2, Metrics::icon, Metrics::icon);
            if (!icon.isNull()) painter.drawImage(iconRect, icon);
            label.adjust(Metrics::icon + Metrics::rowInset, 0, 0, 0);
            const int shortcut = i - first_ + 1;
            painter.setFont(theme_.font(Text::Caption));
            const int gap = Metrics::rowInset;
            if (shortcut <= 9 && label.width() > 130) {
                const auto hint = QStringLiteral("Ctrl + %1").arg(shortcut);
                painter.setPen(theme_.muted);
                painter.drawText(label, Qt::AlignVCenter | Qt::AlignRight, hint);
                label.adjust(0, 0, -painter.fontMetrics().horizontalAdvance(hint) - gap, 0);
            }
            if (!result.kind.isEmpty() && label.width() > 260) {
                painter.setPen(theme_.muted);
                painter.drawText(label, Qt::AlignVCenter | Qt::AlignRight, result.kind);
                label.adjust(0, 0, -painter.fontMetrics().horizontalAdvance(result.kind) - gap, 0);
            }
            painter.setFont(theme_.font(Text::Result));
            painter.setPen(theme_.text);
            if (label.width() <= 0) continue;
            const bool showDetail = !result.detail.isEmpty() && label.width() > 160;
            const int textWidth = painter.fontMetrics().horizontalAdvance(result.name);
            const int nameWidth = showDetail ? std::min(textWidth + 4, label.width() * 3 / 5) : label.width();
            painter.drawText(QRect(label.topLeft(), QSize(nameWidth, label.height())), Qt::AlignVCenter,
                             painter.fontMetrics().elidedText(result.name, Qt::ElideRight, nameWidth));
            if (showDetail) {
                painter.setFont(theme_.font(Text::Caption));
                painter.setPen(theme_.muted);
                const auto detail = label.adjusted(nameWidth + gap, 0, 0, 0);
                painter.drawText(detail, Qt::AlignVCenter,
                                 painter.fontMetrics().elidedText(result.detail, Qt::ElideRight, detail.width()));
            }
        }
        if (count == 0 && rows_ > 0) {
            painter.setPen(theme_.muted);
            painter.drawText(results_.adjusted(Metrics::rowInset, 0, 0, 0), Qt::AlignVCenter,
                             query_.trimmed().isEmpty() ? QStringLiteral("No applications found") :
                                                         QStringLiteral("No matches"));
        }

        if (rows_ > 0 && count > rows_) {
            const int height = results_.height();
            const int thumb = std::max(6, height * rows_ / count);
            const int offset = (height - thumb) * first_ / (count - rows_);
            painter.fillRect(QRect(results_.right(), results_.top() + offset, 2, thumb), theme_.accent);
        }
        painter.setFont(theme_.font(Text::Caption));
        if (!error_.isEmpty()) {
            const QRect message(edge + Metrics::rowInset, bottom - errorHeight, width - 2 * Metrics::rowInset,
                                errorHeight);
            painter.setPen(theme_.muted);
            painter.drawText(message, Qt::AlignVCenter, painter.fontMetrics().elidedText(
                error_, Qt::ElideRight, std::max(0, message.width())));
        }
        painter.setPen(theme_.outline);
        painter.drawLine(edge, bottom, size.width() - edge, bottom);
        const QRect footer(edge + Metrics::rowInset, bottom, width - 2 * Metrics::rowInset, Metrics::footer);
        const auto hint = QStringLiteral("↑ ↓ Navigate    Enter Open    Esc Close");
        painter.setPen(theme_.muted);
        painter.drawText(footer, Qt::AlignVCenter | Qt::AlignRight,
                         painter.fontMetrics().elidedText(hint, Qt::ElideLeft, std::max(0, footer.width())));
        const auto refresh = QStringLiteral("Ctrl + R Refresh");
        if (footer.width() > painter.fontMetrics().horizontalAdvance(hint + refresh) + Metrics::rowInset)
            painter.drawText(footer, Qt::AlignVCenter, refresh);
        updateHover(window_.pointerPosition());
    }

    QImage iconFor(const QString& name, qreal scale) {
        const QString key = name + u'/' + QString::number(scale);
        if (const auto it = icons_.constFind(key); it != icons_.constEnd()) return it.value();
        auto icon = Applications::icon(name);
        if (icon.isNull()) icon = QIcon::fromTheme(QStringLiteral("application-x-executable"));
        const auto image = icon.pixmap(QSize(Metrics::icon, Metrics::icon), scale).toImage();
        icons_.insert(key, image);
        return image;
    }

    int rowAt(QPointF point) const {
        if (!results_.contains(point.toPoint())) return -1;
        const int index = first_ + (point.toPoint().y() - results_.top()) / Metrics::row;
        return index < matches_.size() ? index : -1;
    }

    void updateHover(QPointF point) {
        const int next = rowAt(point);
        hover_.setTarget(next < 0 ? QString() : QString::number(next));
    }

    void keepSelectionVisible() {
        const int count = static_cast<int>(matches_.size());
        if (rows_ <= 0 || count == 0) {
            first_ = 0;
            return;
        }
        first_ = std::clamp(first_, 0, std::max(0, count - rows_));
        if (selected_ < first_) first_ = selected_;
        else if (selected_ >= first_ + rows_) first_ = selected_ - rows_ + 1;
    }

    void moveSelection(int delta) {
        if (matches_.isEmpty()) return;
        selected_ = std::clamp(selected_ + delta, 0, static_cast<int>(matches_.size()) - 1);
        keepSelectionVisible();
        window_.redraw();
    }

    void click(QPointF point) {
        const int index = rowAt(point);
        if (index >= 0) {
            selected_ = index;
            launch();
        }
    }

    void showError(const QString& text) {
        error_ = text;
        window_.resize(Metrics::contentSize(static_cast<int>(matches_.size()), !error_.isEmpty()), 0);
        window_.redraw();
    }

    void updateWindows(const QJsonObject& snapshot) {
        auto windows = runningWindows(snapshot);
        if (snapshot.isEmpty()) focusing_ = false;
        if (windows_ == windows) return;
        windows_ = std::move(windows);
        refreshMatches();
    }

    void refreshMatches() {
        matches_.clear();
        const auto words = query_.simplified().split(u' ', Qt::SkipEmptyParts);
        for (const auto& window : windows_) {
            const auto* app = apps_.forWindow(window.appId);
            const auto searchable = window.title + u' ' + window.appId + u' ' + (app ? app->name : QString());
            if (!std::ranges::all_of(words, [&](const auto& word) {
                    return searchable.contains(word, Qt::CaseInsensitive);
                })) continue;
            const auto name = app ? app->name : window.appId;
            const auto detail = QStringLiteral("%1Workspace %2")
                .arg(name.isEmpty() ? QString() : name + QStringLiteral(" · "))
                .arg(window.workspace + 1);
            matches_.append({window.title, detail, app ? app->icon : window.appId, QStringLiteral("Window"), window.id});
        }
        if (!words.isEmpty() || matches_.size() < Metrics::maxRows) {
            for (const int index : apps_.search(query_, usage_)) {
                const auto& entry = apps_.entries().at(index);
                matches_.append({entry.name, entry.description, entry.icon, entry.kind, 0, &entry});
                if (words.isEmpty() && matches_.size() >= Metrics::maxRows) break;
            }
        }
        selected_ = std::clamp(selected_, 0, std::max(0, static_cast<int>(matches_.size()) - 1));
        window_.resize(Metrics::contentSize(static_cast<int>(matches_.size()), !error_.isEmpty()), 0);
        window_.redraw();
    }

    void launch() {
        if (matches_.isEmpty() || focusing_ || process_.state() != QProcess::NotRunning) return;
        const auto& result = matches_.at(selected_);
        if (result.window > 0) {
            focusing_ = ipc_.send(windowCommand(QStringLiteral("focus_window"), result.window));
            if (!focusing_) showError(QStringLiteral("Compositor connection unavailable"));
        } else if (result.app) {
            pendingApp_ = result.app->id;
            if (!Applications::launch(process_, *result.app)) {
                pendingApp_.clear();
                showError(QStringLiteral("The gio desktop application launcher is unavailable"));
            }
        }
    }

    void keyPress(uint32_t key, const QString& text, bool ctrl) {
        if (ctrl && key >= XKB_KEY_1 && key <= XKB_KEY_9) {
            const auto row = static_cast<int>(key - XKB_KEY_1);
            if (row < rows_ && first_ + row < matches_.size()) {
                selected_ = first_ + row;
                launch();
            }
            return;
        }
        switch (key) {
        case XKB_KEY_Escape: close(); return;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter: launch(); return;
        case XKB_KEY_Up: moveSelection(-1); return;
        case XKB_KEY_Down: case XKB_KEY_Tab: moveSelection(1); return;
        case XKB_KEY_ISO_Left_Tab: moveSelection(-1); return;
        case XKB_KEY_Page_Up: moveSelection(-std::max(1, rows_ - 1)); return;
        case XKB_KEY_Page_Down: moveSelection(std::max(1, rows_ - 1)); return;
        default: break;
        }

        if (ctrl) {
            if (key == XKB_KEY_r || key == XKB_KEY_R) {
                matches_.clear();
                apps_ = Applications();
                icons_.clear();
                error_.clear();
                selected_ = first_ = 0;
                refreshMatches();
            }
            if (key == XKB_KEY_a || key == XKB_KEY_A) {
                selectAll_ = !query_.isEmpty();
                cursor_ = query_.size();
                window_.redraw();
            }
            return;
        }

        QTextBoundaryFinder bounds(QTextBoundaryFinder::Grapheme, query_);
        bounds.setPosition(cursor_);
        const auto previous = std::max<qsizetype>(0, bounds.toPreviousBoundary());
        bounds.setPosition(cursor_);
        auto next = bounds.toNextBoundary();
        if (next < 0) next = query_.size();

        if (key == XKB_KEY_Left || key == XKB_KEY_Right || key == XKB_KEY_Home || key == XKB_KEY_End) {
            if (key == XKB_KEY_Left) cursor_ = selectAll_ ? 0 : previous;
            else if (key == XKB_KEY_Right) cursor_ = selectAll_ ? query_.size() : next;
            else cursor_ = key == XKB_KEY_Home ? 0 : query_.size();
            selectAll_ = false;
            window_.redraw();
            return;
        }
        const bool deleteKey = key == XKB_KEY_BackSpace || key == XKB_KEY_Delete;
        if (!deleteKey && (text.isEmpty() || !text.front().isPrint() || query_.size() > 256)) return;
        if (selectAll_) {
            query_.clear();
            cursor_ = 0;
            selectAll_ = false;
        } else if (key == XKB_KEY_BackSpace) {
            query_.remove(previous, cursor_ - previous);
            cursor_ = previous;
        } else if (key == XKB_KEY_Delete) {
            query_.remove(cursor_, next - cursor_);
        }
        if (!deleteKey) {
            query_.insert(cursor_, text);
            cursor_ += text.size();
        }
        error_.clear();
        selected_ = 0;
        first_ = 0;
        refreshMatches();
    }

    ShellTheme theme_;
    Applications apps_;
    QSettings history_;
    QHash<QString, int> usage_;
    QString pendingApp_;
    QVector<ShellWindow> windows_;
    QVector<Result> matches_;
    LayerWindow window_;
    IpcClient ipc_;
    HoverFeedback hover_;
    QProcess process_;
    QString query_;
    QString error_;
    qsizetype cursor_ = 0;
    int selected_ = 0;
    int first_ = 0;
    int rows_ = 0;
    QRect results_;
    QHash<QString, QImage> icons_;
    bool selectAll_ = false;
    bool focusing_ = false;
};

}  // namespace
}  // namespace silenwm

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("silen-launcher"));
    silenwm::Applications::initializeIconTheme();
    silenwm::init_logging(silenwm::LogLevel::Info);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("SilenWM application launcher"));
    parser.addHelpOption();
    const QCommandLineOption list(QStringLiteral("list-apps"),
                                  QStringLiteral("List discovered desktop entries and exit"));
    parser.addOption(list);
    parser.process(app);
    if (parser.isSet(list)) {
        const silenwm::Applications apps;
        QTextStream out(stdout);
        for (const auto& entry : apps.entries()) out << entry.id << '\t' << entry.name << '\n';
        return 0;
    }
    const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    const auto display = QFileInfo(qEnvironmentVariable("WAYLAND_DISPLAY", "wayland-0")).fileName();
    QLockFile instance(runtime + QStringLiteral("/silen-launcher-") + display + QStringLiteral(".lock"));
    instance.setStaleLockTime(0);
    if (!runtime.isEmpty() && !instance.tryLock(0)) {
        return instance.error() == QLockFile::LockFailedError ? 0 : 1;
    }
    silenwm::ConfigManager config;
    if (!config.load()) return 1;
    silenwm::Launcher launcher(config.get());
    return launcher.start() ? app.exec() : 1;
}
