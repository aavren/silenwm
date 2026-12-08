#include "wallpaper_picker.hpp"

#include "silenwm/common/settings.hpp"
#include "silenwm/shell/wallpaper.hpp"

#include <QAbstractListModel>
#include <QCache>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QListView>
#include <QPainter>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <atomic>
#include <memory>
#include <unistd.h>

namespace silenwm {

namespace {

constexpr QSize thumbnailArea{156, 100};
constexpr QSize wallpaperCell{174, 130};
constexpr int thumbnailRole = Qt::UserRole + 1;

class WallpaperDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override {
        return wallpaperCell;
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        const auto* widget = option.widget;
        widget->style()->drawPrimitive(QStyle::PE_PanelItemViewItem, &option, painter, widget);
        const QRect preview(option.rect.left() + (option.rect.width() - thumbnailArea.width()) / 2,
                            option.rect.top() + 6, thumbnailArea.width(), thumbnailArea.height());
        const auto image = index.data(thumbnailRole).value<QImage>();
        if (image.isNull()) {
            QIcon::fromTheme("image-x-generic").paint(painter, preview, Qt::AlignCenter);
        } else {
            auto size = image.size().scaled(preview.size(), Qt::KeepAspectRatio);
            size = size.expandedTo({1, 1});
            QRect target(QPoint(), size);
            target.moveCenter(preview.center());
            painter->save();
            painter->setRenderHint(QPainter::SmoothPixmapTransform);
            painter->drawImage(target, image);
            painter->restore();
        }
        const QRect caption(option.rect.left() + 6, preview.bottom() + 2,
                            option.rect.width() - 12, option.rect.bottom() - preview.bottom() - 3);
        painter->save();
        painter->setFont(option.font);
        painter->setPen(option.palette.color(option.state & QStyle::State_Selected
                            ? QPalette::HighlightedText : QPalette::Text));
        painter->drawText(caption, Qt::AlignCenter,
            option.fontMetrics.elidedText(index.data().toString(), Qt::ElideMiddle, caption.width()));
        painter->restore();
    }
};

} // namespace

class WallpaperModel : public QAbstractListModel {
public:
    explicit WallpaperModel(QString directory, QObject* parent)
        : QAbstractListModel(parent), directory_(std::move(directory)) {

        debounce_.setSingleShot(true);
        debounce_.setInterval(160);
        connect(&watcher_, &QFileSystemWatcher::directoryChanged, &debounce_, [this] { debounce_.start(); });
        connect(&debounce_, &QTimer::timeout, this, [this] { refresh(); });
        connect(&watcher_, &QFileSystemWatcher::fileChanged, this, [this](const QString& path) {
            images_.remove(path);
            failed_.remove(path);
            if (QFileInfo(path).isFile() && !watcher_.files().contains(path)) watcher_.addPath(path);
            debounce_.start();
        });
        connect(&listing_, &QFutureWatcherBase::finished, this, [this] {
            beginResetModel();
            items_ = listing_.result();
            images_.clear();
            failed_.clear();
            endResetModel();
            if (pendingRefresh_) {
                pendingRefresh_ = false;
                refresh();
            }
        });
        refresh();
    }
    ~WallpaperModel() override { active_->store(false); }

    void refresh() {
        if (listing_.isRunning()) { pendingRefresh_ = true; return; }
        if (watcher_.directories().isEmpty() && QFileInfo(directory_).isDir()) watcher_.addPath(directory_);
        ++generation_;
        listing_.setFuture(QtConcurrent::run([directory = directory_] { return discoverWallpapers(directory); }));
    }
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : items_.size(); }
    int rowFor(const QString& path) const { return items_.indexOf(path); }
    QVariant data(const QModelIndex& index, int role) const override {
        if (!index.isValid() || index.row() >= items_.size()) return {};
        const auto& path = items_[index.row()];
        if (role == Qt::DisplayRole) return QFileInfo(path).completeBaseName();
        if (role == Qt::UserRole || role == Qt::ToolTipRole) return path;
        if (role != thumbnailRole) return {};
        if (auto* image = images_.object(path)) return *image;
        if (!failed_.contains(path) && !waiting_.contains(path) && waiting_.size() < 24)
            const_cast<WallpaperModel*>(this)->request(path);
        return {};
    }

private:
    void request(const QString& path) {
        waiting_.insert(path);
        if (!watcher_.files().contains(path)) {
            const auto paths = watcher_.files();
            if (paths.size() >= 128) watcher_.removePath(paths.first());
            watcher_.addPath(path);
        }
        auto* task = new QFutureWatcher<QImage>(this);
        connect(task, &QFutureWatcherBase::finished, this, [this, task, path, generation = generation_] {
            waiting_.remove(path);
            if (generation == generation_) {
                const auto image = task->result();
                if (image.isNull()) failed_.insert(path);
                else images_.insert(path, new QImage(image));
            }
            task->deleteLater();
            if (!items_.isEmpty()) emit dataChanged(index(0), index(items_.size() - 1), {thumbnailRole});
        }, Qt::QueuedConnection);
        static QThreadPool pool;
        pool.setMaxThreadCount(2);
        task->setFuture(QtConcurrent::run(&pool, [path, active = active_] {
            return active->load() ? wallpaperThumbnail(path) : QImage{};
        }));
    }

    QString directory_;
    QStringList items_;
    mutable QCache<QString, QImage> images_{128};
    QSet<QString> waiting_, failed_;
    QFileSystemWatcher watcher_;
    QTimer debounce_;
    QFutureWatcher<QStringList> listing_;
    std::shared_ptr<std::atomic_bool> active_ = std::make_shared<std::atomic_bool>(true);
    int generation_ = 0;
    bool pendingRefresh_ = false;
};

WallpaperPicker::WallpaperPicker(Commit commit, QWidget* parent)
    : QWidget(parent), commit_(std::move(commit)), model_(nullptr),
      outputs_(new QComboBox(this)), grid_(new QListView(this)) {
    const auto directory = QString::fromStdString(wallpaper_directory().string());
    const bool available = !directory.isEmpty() && geteuid() != 0 && QDir().mkpath(directory);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* toolbar = new QHBoxLayout;
    outputs_->addItem("All displays", QString{});
    toolbar->addWidget(outputs_);
    toolbar->addStretch();
    auto* open = new QPushButton("Open Wallpapers Folder", this);
    auto* refresh = new QPushButton("Refresh", this);
    auto* reset = new QPushButton("Clear selection", this);
    toolbar->addWidget(open);
    toolbar->addWidget(refresh);
    toolbar->addWidget(reset);
    layout->addLayout(toolbar);
    if (!available) layout->addWidget(new QLabel("Could not open ~/Pictures/Wallpapers/.", this));
    model_ = new WallpaperModel(available ? directory : "/dev/null", this);
    grid_->setModel(model_);
    grid_->setItemDelegate(new WallpaperDelegate(grid_));
    grid_->setViewMode(QListView::IconMode);
    grid_->setResizeMode(QListView::Adjust);
    grid_->setMovement(QListView::Static);
    grid_->setUniformItemSizes(true);
    grid_->setWrapping(true);
    grid_->setLayoutMode(QListView::Batched);
    grid_->setGridSize(wallpaperCell);
    grid_->setMinimumHeight(285);
    layout->addWidget(grid_);
    open->setEnabled(available);
    connect(open, &QPushButton::clicked, this, [directory] { QDesktopServices::openUrl(QUrl::fromLocalFile(directory)); });
    connect(refresh, &QPushButton::clicked, model_, [this] { model_->refresh(); });
    connect(outputs_, &QComboBox::currentIndexChanged, this, [this] { highlight(); });
    connect(model_, &QAbstractItemModel::modelReset, this, [this] { highlight(); });
    const auto choose = [this](const QString& path) {
        const auto output = outputs_->currentData().toString();
        if (output.isEmpty()) {
            commit_("all", path);
            return;
        }
        auto overrides = appearance_.value("output_wallpapers").toObject();
        if (path.isEmpty()) overrides.remove(output);
        else overrides.insert(output, path);
        commit_("output_wallpapers", overrides);
    };
    connect(grid_, &QListView::clicked, this, [choose](const QModelIndex& item) { choose(item.data(Qt::UserRole).toString()); });
    connect(grid_, &QListView::activated, this, [choose](const QModelIndex& item) { choose(item.data(Qt::UserRole).toString()); });
    connect(reset, &QPushButton::clicked, this, [choose] { choose({}); });
}

void WallpaperPicker::synchronize(const QJsonObject& appearance, const QJsonArray& outputs) {
    appearance_ = appearance;
    const auto selected = outputs_->currentData().toString();
    QStringList names;
    for (const auto& output : outputs) names.append(output.toObject().value("name").toString());
    QStringList current;
    for (int i = 1; i < outputs_->count(); ++i) current.append(outputs_->itemData(i).toString());
    if (names != current) {
        const QSignalBlocker blocker(outputs_);
        outputs_->clear();
        outputs_->addItem("All displays", QString{});
        for (const auto& name : names) outputs_->addItem(name, name);
        outputs_->setCurrentIndex(qMax(0, outputs_->findData(selected)));
    }
    highlight();
}

void WallpaperPicker::highlight() {
    const auto output = outputs_->currentData().toString();
    auto path = appearance_.value("wallpaper").toString();
    const auto overrides = appearance_.value("output_wallpapers").toObject();
    if (overrides.contains(output)) path = overrides.value(output).toString();
    const int row = model_->rowFor(path);
    if (row >= 0) grid_->setCurrentIndex(model_->index(row));
    else {
        grid_->clearSelection();
        grid_->setCurrentIndex({});
    }
}

} // namespace silenwm
