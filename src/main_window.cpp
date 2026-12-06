#include "main_window.h"
#include "markdown_viewer.h"
#include "pdf_viewer.h"
#include "video_viewer.h"
#include "xmind_viewer.h"
#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QFileIconProvider>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QSplitter>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTreeView>
#include <QVBoxLayout>
#include <QStyle>
#include <QDebug>
#include <algorithm>
#include <stdexcept>
#include <QStandardItemModel>
#include <QDirIterator>
#include <QFutureWatcher>
#include <functional>
#include <QtConcurrent/QtConcurrentRun>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), splitter_(new QSplitter(Qt::Horizontal, this)),
      tree_(new QTreeView(this)), model_(new QStandardItemModel(this)),
      filter_(new QLineEdit(this)),
      status_(new QLabel(this)) {
    searchModel_ = new QStandardItemModel(this);
    tree_->setObjectName("workspaceTree");
    filter_->setObjectName("workspaceSearch");
    setWindowTitle(tr("研习 · Native Study Workbench"));
    resize(1440, 900);
    directoryWatcher_ = new QFileSystemWatcher(this);
    scanTimer_ = new QTimer(this);
    scanTimer_->setSingleShot(true);
    scanTimer_->setInterval(250);
    connect(directoryWatcher_, &QFileSystemWatcher::directoryChanged, this, [this] { scanTimer_->start(); });
    connect(scanTimer_, &QTimer::timeout, this, &MainWindow::scanWorkspace);
    tree_->setModel(model_);
    tree_->setHeaderHidden(true);
    tree_->setAnimated(false);
    filter_->setPlaceholderText(tr("按文件名搜索 / Filter files"));
    filter_->setClearButtonEnabled(true);
    auto *folder = new QPushButton(tr("打开复习目录…"), this);
    auto *sidebar = new QWidget(this);
    auto *sidebarLayout = new QVBoxLayout(sidebar);
    sidebarLayout->addWidget(folder);
    sidebarLayout->addWidget(filter_);
    sidebarLayout->addWidget(tree_, 1);
    sidebar->setMinimumWidth(180);
    splitter_->addWidget(sidebar);
    tabs_.append(makePane());
    splitter_->addWidget(tabs_.front());
    splitter_->setStretchFactor(1, 1);
    setCentralWidget(splitter_);
    statusBar()->addWidget(status_, 1);
    connect(folder, &QPushButton::clicked, this, &MainWindow::browseWorkspace);
    connect(filter_, &QLineEdit::textChanged, this, &MainWindow::filterWorkspace);
    connect(tree_, &QTreeView::doubleClicked, this, &MainWindow::openFromTree);
    connect(splitter_, &QSplitter::splitterMoved, this, [this] { persistSession(); });
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *now) {
        for (int i = 0; now && i < tabs_.size(); ++i)
            if (now == tabs_[i] || tabs_[i]->isAncestorOf(now)) { activePane_ = i; break; }
    });

    auto *file = menuBar()->addMenu(tr("文件 / File"));
    file->addAction(tr("打开目录…"), QKeySequence(QStringLiteral("Ctrl+Shift+O")), this, &MainWindow::browseWorkspace);
    file->addAction(tr("打开文件…"), QKeySequence::Open, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("打开本地复习资料"), workspace_);
        if (!path.isEmpty()) openDocument(path);
    });
    file->addAction(tr("保存"), QKeySequence::Save, this, [this] {
        if (auto *viewer = activeDocument(); viewer && !viewer->save()) showError(tr("保存失败: %1").arg(viewer->path()));
    });
    file->addAction(tr("导出…"), QKeySequence(QStringLiteral("Ctrl+Shift+E")), this, [this] {
        auto *viewer = activeDocument();
        if (!viewer) return;
        const QString suffix = QFileInfo(viewer->path()).suffix().toLower();
        const QString formats = suffix == "xmind" ? tr("PDF (*.pdf);;SVG (*.svg);;PNG (*.png);;Markdown (*.md)")
            : suffix == "md" || suffix == "markdown" ? tr("PDF (*.pdf);;HTML (*.html);;Markdown (*.md)") : tr("PDF (*.pdf)");
        const QString target = QFileDialog::getSaveFileName(this, tr("导出资料"), viewer->path() + ".pdf", formats);
        if (!target.isEmpty() && !viewer->exportTo(target)) showError(tr("导出失败: %1").arg(target));
    });
    file->addAction(tr("关闭标签"), QKeySequence::Close, this, [this] { closeTab(activePane(), activePane()->currentIndex()); });
    auto *view = menuBar()->addMenu(tr("视图 / View"));
    view->addAction(tr("左右分屏"), QKeySequence(QStringLiteral("Ctrl+\\")), this, &MainWindow::splitWorkspace);
    view->addAction(tr("移到另一栏"), QKeySequence(QStringLiteral("Ctrl+Shift+M")), this, &MainWindow::moveTab);
    view->addAction(tr("明亮 / 深色主题"), QKeySequence(QStringLiteral("Ctrl+Shift+T")), this, &MainWindow::toggleTheme);
    view->addAction(tr("文件搜索"), QKeySequence(QStringLiteral("Ctrl+P")), filter_, qOverload<>(&QWidget::setFocus));

    const QVariantMap session = state_.get("window", QVariantMap{}).toMap();
    dark_ = session.value("dark", false).toBool();
    applyTheme();
    const QString folderPath = session.value("workspace").toString();
    if (QFileInfo(folderPath).isDir()) openWorkspace(folderPath);
    const QVariantList panes = session.value("panes").toList();
    if (panes.size() > 1) splitWorkspace();
    for (int pane = 0; pane < panes.size() && pane < tabs_.size(); ++pane) {
        const QVariantMap lane = panes[pane].toMap();
        for (const QVariant &path : lane.value("files").toList())
            if (QFileInfo(path.toString()).isFile()) openDocument(path.toString(), pane);
        const int selected = lane.value("selected", 0).toInt();
        if (selected >= 0 && selected < tabs_[pane]->count()) tabs_[pane]->setCurrentIndex(selected);
    }
    activePane_ = std::clamp(session.value("active", 0).toInt(), 0, int(tabs_.size()) - 1);
    QList<int> sizes;
    for (const QVariant &size : session.value("sizes").toList()) sizes.append(size.toInt());
    splitter_->setSizes(sizes.size() == splitter_->count() ? sizes : tabs_.size() == 2 ? QList<int>{240, 600, 600} : QList<int>{240, 1200});
    restoring_ = false;
}

MainWindow::~MainWindow() {
    shuttingDown_ = true;
    scanTimer_->stop();
    ++workspaceGeneration_;
    for (auto *pane : tabs_) {
        while (pane->count()) {
            auto *viewer = qobject_cast<DocumentViewer *>(pane->widget(0));
            pane->removeTab(0);
            if (viewer) { viewer->shutdown(); delete viewer; }
        }
    }
}

QTabWidget *MainWindow::makePane() {
    auto *pane = new QTabWidget(this);
    pane->setTabsClosable(true);
    pane->setMovable(true);
    pane->setDocumentMode(true);
    pane->setMinimumWidth(260);
    connect(pane, &QTabWidget::tabCloseRequested, this, [this, pane](int index) { closeTab(pane, index); });
    connect(pane, &QTabWidget::currentChanged, this, [this, pane] { if (!restoring_ && !shuttingDown_) { activePane_ = tabs_.indexOf(pane); persistSession(); } });
    connect(pane->tabBar(), &QTabBar::tabMoved, this, [this] { persistSession(); });
    return pane;
}

QTabWidget *MainWindow::activePane() const { return tabs_[std::clamp(activePane_, 0, int(tabs_.size()) - 1)]; }
DocumentViewer *MainWindow::activeDocument() const { return qobject_cast<DocumentViewer *>(activePane()->currentWidget()); }

DocumentViewer *MainWindow::createViewer(const QString &path, QWidget *parent) {
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == "pdf") return new PdfViewer(path, &state_, parent);
    if (ext == "md" || ext == "markdown") return new MarkdownViewer(path, &state_, parent);
    if (ext == "xmind") return new XMindViewer(path, &state_, parent);
    if (QStringList{"mp4", "mkv", "flv", "mov", "webm", "avi"}.contains(ext)) return new VideoViewer(path, &state_, parent);
    throw std::runtime_error(tr("不支持的本地文件格式: %1").arg(ext).toStdString());
}

void MainWindow::openDocument(const QString &path, int pane) {
    if (pane < 0) pane = activePane_;
    if (pane < 0 || pane >= tabs_.size()) return;
    const QString absolute = QFileInfo(path).canonicalFilePath();
    if (absolute.isEmpty() || !QFileInfo(absolute).isFile()) { showError(tr("文件不存在: %1").arg(path)); return; }
    for (auto *lane : tabs_) for (int i = 0; i < lane->count(); ++i)
        if (auto *viewer = qobject_cast<DocumentViewer *>(lane->widget(i)); viewer && viewer->path() == absolute) {
            lane->setCurrentIndex(i); activePane_ = tabs_.indexOf(lane); return;
        }
    try {
        auto *viewer = createViewer(absolute, tabs_[pane]);
        connect(viewer, &DocumentViewer::statusMessage, this, &MainWindow::showError);
        connect(viewer, &DocumentViewer::dirtyChanged, this, [this, viewer](bool dirty) {
            for (auto *lane : tabs_) if (const int index = lane->indexOf(viewer); index >= 0)
                lane->setTabText(index, (dirty ? QStringLiteral("● ") : QString{}) + QFileInfo(viewer->path()).fileName());
        });
        tabs_[pane]->addTab(viewer, QFileInfo(absolute).fileName());
        tabs_[pane]->setCurrentWidget(viewer);
        activePane_ = pane;
        if (workspace_.isEmpty()) openWorkspace(QFileInfo(absolute).absolutePath());
        persistSession();
    } catch (const std::exception &error) { showError(QString::fromUtf8(error.what())); }
}

void MainWindow::openWorkspace(const QString &directory) {
    const QFileInfo info(directory);
    if (!info.isDir()) { showError(tr("目录不存在: %1").arg(directory)); return; }
    workspace_ = info.canonicalFilePath();
    MarkdownViewer::prewarmWorkspace(workspace_);
    ++workspaceGeneration_;
    workspaceFiles_.clear();
    scanWorkspace();
    persistSession();
}

void MainWindow::scanWorkspace() {
    if (workspace_.isEmpty()) return;
    if (scanning_) { scanTimer_->start(); return; }
    scanning_ = true;
    const quint64 generation = workspaceGeneration_;
    const QString root = workspace_;
    auto *watcher = new QFutureWatcher<QStringList>(this);
    connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher, generation] {
        scanning_ = false;
        if (!shuttingDown_ && generation == workspaceGeneration_) {
            const QStringList entries = watcher->result();
            QHash<QString, QStandardItem *> parents;
            QStringList directories{workspace_};
            QFileIconProvider icons;
            model_->clear();
            parents.insert(workspace_, model_->invisibleRootItem());
            workspaceFiles_.clear();
            for (const QString &path : entries) {
                const QFileInfo info(path);
                auto *item = new QStandardItem(icons.icon(info), info.fileName());
                item->setEditable(false); item->setData(path, Qt::UserRole);
                auto *parent = parents.value(info.absolutePath(), model_->invisibleRootItem());
                parent->appendRow(item);
                if (info.isDir()) { parents.insert(path, item); if (!info.isSymLink()) directories.append(path); }
                else workspaceFiles_.append(path);
            }
            const auto previous = directoryWatcher_->directories();
            if (!previous.isEmpty()) directoryWatcher_->removePaths(previous);
            directoryWatcher_->addPaths(directories);
            rebuildSearchResults();
        } else scanTimer_->start();
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([root] {
        QStringList entries;
        std::function<void(const QString &)> visit = [&](const QString &directory) {
            const auto children = QDir(directory).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Readable, QDir::DirsFirst | QDir::Name);
            for (const QFileInfo &child : children) {
                entries.append(child.absoluteFilePath());
                if (child.isDir() && !child.isSymLink()) visit(child.absoluteFilePath());
            }
        };
        visit(root);
        return entries;
    }));
}

void MainWindow::splitWorkspace() {
    if (tabs_.size() == 2) return;
    auto *pane = makePane();
    tabs_.append(pane);
    splitter_->addWidget(pane);
    splitter_->setStretchFactor(2, 1);
    splitter_->setSizes({240, 600, 600});
    persistSession();
}

void MainWindow::moveTab() {
    auto *from = activePane();
    const int index = from->currentIndex();
    if (index < 0) return;
    splitWorkspace();
    auto *to = tabs_[1 - tabs_.indexOf(from)];
    auto *widget = from->widget(index);
    const QString title = from->tabText(index);
    from->removeTab(index);
    to->addTab(widget, title);
    to->setCurrentWidget(widget);
    activePane_ = tabs_.indexOf(to);
    persistSession();
}

bool MainWindow::permitClose(DocumentViewer *viewer) {
    if (!viewer || !viewer->isDirty()) return true;
    const auto answer = QMessageBox::question(this, tr("未保存的编辑"), tr("保存 %1 的修改？").arg(viewer->path()), QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    return answer == QMessageBox::Discard || (answer == QMessageBox::Save && viewer->save());
}

void MainWindow::closeTab(QTabWidget *pane, int index) {
    if (!pane || index < 0) return;
    auto *viewer = qobject_cast<DocumentViewer *>(pane->widget(index));
    if (!permitClose(viewer)) return;
    pane->removeTab(index);
    if (viewer) { viewer->shutdown(); delete viewer; }
    persistSession();
}

void MainWindow::persistSession() {
    if (restoring_ || shuttingDown_) return;
    QVariantList panes;
    for (auto *pane : tabs_) {
        QVariantList files;
        for (int i = 0; i < pane->count(); ++i) if (auto *viewer = qobject_cast<DocumentViewer *>(pane->widget(i))) files.append(viewer->path());
        panes.append(QVariantMap{{"files", files}, {"selected", pane->currentIndex()}});
    }
    QVariantList sizes;
    for (int size : splitter_->sizes()) sizes.append(size);
    state_.set("window", QVariantMap{{"workspace", workspace_}, {"dark", dark_}, {"panes", panes}, {"sizes", sizes}, {"active", activePane_}});
}

void MainWindow::browseWorkspace() { const QString folder = QFileDialog::getExistingDirectory(this, tr("打开已有复习目录"), workspace_); if (!folder.isEmpty()) openWorkspace(folder); }
void MainWindow::filterWorkspace(const QString &) { rebuildSearchResults(); }
void MainWindow::rebuildSearchResults() {
    const QString query = filter_->text().trimmed();
    searchModel_->clear();
    if (query.isEmpty()) { tree_->setModel(model_); tree_->setRootIndex({}); return; }
    for (const QString &path : workspaceFiles_) {
        if (!QFileInfo(path).fileName().contains(query, Qt::CaseInsensitive)) continue;
        auto *item = new QStandardItem(QDir(workspace_).relativeFilePath(path));
        item->setEditable(false); item->setData(path, Qt::UserRole); searchModel_->appendRow(item);
    }
    tree_->setModel(searchModel_);
    tree_->setRootIndex({});
}
void MainWindow::openFromTree(const QModelIndex &index) {
    const QString path = index.data(Qt::UserRole).toString();
    if (QFileInfo(path).isFile()) openDocument(path);
}
void MainWindow::toggleTheme() { dark_ = !dark_; applyTheme(); persistSession(); }
void MainWindow::applyTheme() {
    QPalette palette = QApplication::style()->standardPalette();
    if (dark_) {
        palette.setColor(QPalette::Window, QColor("#20242a")); palette.setColor(QPalette::WindowText, QColor("#e4e8ed"));
        palette.setColor(QPalette::Base, QColor("#292e36")); palette.setColor(QPalette::AlternateBase, QColor("#323841"));
        palette.setColor(QPalette::Text, QColor("#e4e8ed")); palette.setColor(QPalette::Button, QColor("#323841"));
        palette.setColor(QPalette::ButtonText, QColor("#e4e8ed")); palette.setColor(QPalette::Highlight, QColor("#3469a8"));
        palette.setColor(QPalette::HighlightedText, Qt::white);
    }
    setPalette(palette);
}
void MainWindow::showError(const QString &message) { status_->setText(message); statusBar()->showMessage(message, 15000); qWarning().noquote() << message; if (QApplication::platformName() != "offscreen") QMessageBox::warning(this, tr("资料处理失败"), message); }
void MainWindow::closeEvent(QCloseEvent *event) {
    for (auto *pane : tabs_) for (int i = 0; i < pane->count(); ++i) if (!permitClose(qobject_cast<DocumentViewer *>(pane->widget(i)))) { event->ignore(); return; }
    persistSession();
    for (auto *pane : tabs_) for (int i = 0; i < pane->count(); ++i) if (auto *viewer = qobject_cast<DocumentViewer *>(pane->widget(i))) viewer->shutdown();
    QMainWindow::closeEvent(event);
}
int MainWindow::paneCount() const { return tabs_.size(); }
int MainWindow::tabCount(int pane) const { return pane >= 0 && pane < tabs_.size() ? tabs_[pane]->count() : 0; }
QString MainWindow::workspace() const { return workspace_; }
StateStore *MainWindow::stateStore() { return &state_; }
