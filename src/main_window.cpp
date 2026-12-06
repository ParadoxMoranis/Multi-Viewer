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
#include "workspace_index.h"
#include <QPropertyAnimation>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QCursor>
#include <QDateTime>
#include <QResizeEvent>
#include <QFrame>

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
    shell_ = new QWidget(this);
    shell_->setObjectName("workbenchShell");
    auto *shellLayout = new QVBoxLayout(shell_);
    shellLayout->setContentsMargins(18,14,32,14);
    shellLayout->setSpacing(14);
    auto *heading = new QHBoxLayout;
    auto *brand = new QLabel(tr("研习"),shell_);
    brand->setObjectName("workbenchBrand");
    auto *subtitle = new QLabel(tr("STUDY WORKBENCH  /  本地专注空间"),shell_);
    subtitle->setObjectName("secondaryText");
    auto *folder = new QPushButton(tr("打开目录"),shell_);
    folder->setObjectName("accentButton");
    auto *splitButton = new QPushButton(tr("左右分屏"),shell_);
    connect(splitButton,&QPushButton::clicked,this,&MainWindow::splitWorkspace);
    heading->addWidget(brand);heading->addWidget(subtitle);heading->addStretch();heading->addWidget(splitButton);heading->addWidget(folder);
    shellLayout->addLayout(heading);
    workspaceLabel_=new QLabel(tr("从 File → Open directory 开始，光标靠近右侧唤出资料目录。"),shell_);
    workspaceLabel_->setObjectName("secondaryText");
    shellLayout->addWidget(workspaceLabel_);
    tabs_.append(makePane());
    splitter_->addWidget(tabs_.front());
    splitter_->setStretchFactor(0,1);
    shellLayout->addWidget(splitter_,1);
    setCentralWidget(shell_);

    drawer_=new QWidget(shell_);
    drawer_->setObjectName("directoryDrawer");
    drawer_->setAttribute(Qt::WA_StyledBackground,true);
    drawer_->setAttribute(Qt::WA_NativeWindow);
    auto *drawerLayout=new QVBoxLayout(drawer_);
    drawerLayout->setContentsMargins(18,18,18,18);drawerLayout->setSpacing(12);
    auto *drawerHeading=new QHBoxLayout;
    auto *drawerTitle=new QLabel(tr("资料目录"),drawer_);drawerTitle->setObjectName("drawerTitle");
    drawerPin_=new QPushButton(tr("固定"),drawer_);drawerPin_->setCheckable(true);drawerPin_->setObjectName("directoryPin");
    drawerHeading->addWidget(drawerTitle);drawerHeading->addStretch();drawerHeading->addWidget(drawerPin_);
    drawerLayout->addLayout(drawerHeading);
    directorySummary_=new QLabel(tr("尚未选择目录"),drawer_);directorySummary_->setWordWrap(true);directorySummary_->setObjectName("directorySummary");
    drawerLayout->addWidget(directorySummary_);drawerLayout->addWidget(filter_);drawerLayout->addWidget(tree_,1);
    auto *drawerOpen=new QPushButton(tr("Open directory…"),drawer_);
    connect(drawerOpen,&QPushButton::clicked,this,&MainWindow::browseWorkspace);drawerLayout->addWidget(drawerOpen);
    drawerHandle_=new QPushButton(tr("目\n录"),shell_);drawerHandle_->setObjectName("directoryEdgeHandle");
    drawerHandle_->setToolTip(tr("靠近右边缘显示目录 · Ctrl+P 搜索"));
    drawerHandle_->setFocusPolicy(Qt::NoFocus);
    drawerPin_->setFocusPolicy(Qt::NoFocus);
    drawerOpen->setFocusPolicy(Qt::NoFocus);
    filter_->setFocusPolicy(Qt::ClickFocus);
    connect(drawerHandle_,&QPushButton::clicked,this,[this]{setDirectoryDrawerVisible(!drawerVisible_);});
    connect(drawerPin_,&QPushButton::toggled,this,[this](bool pinned){if(pinned)setDirectoryDrawerVisible(true);});
    drawerAnimation_=new QPropertyAnimation(drawer_,"geometry",this);drawerAnimation_->setDuration(160);drawerAnimation_->setEasingCurve(QEasingCurve::OutCubic);
    connect(drawerAnimation_,&QPropertyAnimation::finished,this,[this]{if(!drawerVisible_)drawer_->hide();});
    auto *shadow=new QGraphicsDropShadowEffect(drawer_);shadow->setBlurRadius(28);shadow->setOffset(-5,4);shadow->setColor(QColor(25,55,85,35));drawer_->setGraphicsEffect(shadow);
    drawer_->hide();
    hoverTimer_=new QTimer(this);hoverTimer_->setInterval(60);connect(hoverTimer_,&QTimer::timeout,this,&MainWindow::trackDirectoryHover);hoverTimer_->start();
    statusBar()->addWidget(status_,1);
    connect(folder, &QPushButton::clicked, this, &MainWindow::browseWorkspace);
    connect(filter_, &QLineEdit::textChanged, this, &MainWindow::filterWorkspace);
    connect(tree_, &QTreeView::doubleClicked, this, &MainWindow::openFromTree);
    connect(splitter_, &QSplitter::splitterMoved, this, [this] { persistSession(); });
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *now) {
        for (int i = 0; now && i < tabs_.size(); ++i)
            if (now == tabs_[i] || tabs_[i]->isAncestorOf(now)) { activePane_ = i; break; }
    });

    auto *file = menuBar()->addMenu(tr("File / 文件"));
    file->addAction(tr("Open directory… / 打开目录"), QKeySequence(QStringLiteral("Ctrl+Shift+O")), this, &MainWindow::browseWorkspace);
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
    view->addAction(tr("文件搜索"), QKeySequence(QStringLiteral("Ctrl+P")), this, [this] {setDirectoryDrawerVisible(true);filter_->setFocus();});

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
    splitter_->setSizes(sizes.size() == splitter_->count() ? sizes : tabs_.size() == 2 ? QList<int>{700,700} : QList<int>{1400});
    setMinimumSize(900,600);
    updateDrawerGeometry();
    restoring_ = false;
}

MainWindow::~MainWindow() {
    shuttingDown_ = true;
    scanTimer_->stop();
    hoverTimer_->stop();
    if(scanCancellation_)scanCancellation_->store(true);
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
    if(isViewableFile(path)) return new VideoViewer(path, &state_, parent);
    throw std::runtime_error(tr("不支持的本地文件格式: %1").arg(ext).toStdString());
}

void MainWindow::openDocument(const QString &path, int pane) {
    if (pane < 0) pane = activePane_;
    if (pane < 0 || pane >= tabs_.size()) return;
    const QString absolute = QFileInfo(path).canonicalFilePath();
    if (absolute.isEmpty() || !QFileInfo(absolute).isFile()) { showError(tr("文件不存在: %1").arg(path)); return; }
    try {
        auto *viewer = createViewer(absolute, tabs_[pane]);
        connect(viewer, &DocumentViewer::statusMessage, this, &MainWindow::showError);
        if(auto *video=qobject_cast<VideoViewer *>(viewer)){
            connect(video,&VideoViewer::fullscreenRequested,this,[this](bool enabled){
                if(enabled)showFullScreen();else showNormal();
                for(auto *player:findChildren<VideoViewer *>())player->setFullscreen(enabled);
            });
            video->setFullscreen(isFullScreen());
        }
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
    if(scanCancellation_)scanCancellation_->store(true);
    workspaceLabel_->setText(QFileInfo(workspace_).fileName()+tr("  /  光标靠近右侧浏览资料"));
    workspaceLabel_->setToolTip(workspace_);
    directorySummary_->setText(tr("正在索引：最多 5 层，每个目录 ≤200 个资料文件…"));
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
    const auto cancellation=std::make_shared<std::atomic_bool>(false);
    scanCancellation_=cancellation;
    auto *watcher = new QFutureWatcher<WorkspaceIndex>(this);
    connect(watcher, &QFutureWatcher<WorkspaceIndex>::finished, this, [this, watcher, generation] {
        scanning_ = false;
        if (!shuttingDown_ && generation == workspaceGeneration_) {
            const WorkspaceIndex result=watcher->result();
            QHash<QString,QStandardItem *> parents;
            QFileIconProvider icons;
            model_->clear();
            parents.insert(workspace_,model_->invisibleRootItem());
            workspaceFiles_.clear();
            for(const auto &entry:result.entries){
                const QFileInfo info(entry.path);
                QStandardItem *item=nullptr;
                if(entry.path==workspace_) item=model_->invisibleRootItem();
                else {
                    item=new QStandardItem(icons.icon(info),info.fileName());
                    item->setEditable(false);item->setData(entry.path,Qt::UserRole);
                    item->setToolTip(entry.path);
                    parents.value(info.absolutePath(),model_->invisibleRootItem())->appendRow(item);
                    if(entry.directory)parents.insert(entry.path,item);
                    else workspaceFiles_.append(entry.path);
                }
                if(!entry.notice.isEmpty()){
                    auto *notice=new QStandardItem(entry.notice);notice->setEditable(false);notice->setEnabled(false);notice->setToolTip(entry.notice);item->appendRow(notice);
                }
            }
            const auto previous=directoryWatcher_->directories();if(!previous.isEmpty())directoryWatcher_->removePaths(previous);
            if(!result.directories.isEmpty())directoryWatcher_->addPaths(result.directories);
            directorySummary_->setText(tr("%1 个资料 · %2 个目录\n最多深入 5 层 · 每目录 ≤200 个资料").arg(result.viewableFiles).arg(result.directories.size()));
            if(!result.notices.isEmpty()){
                directorySummary_->setText(directorySummary_->text()+tr("\n%1 处目录限制，详见树中提示").arg(result.notices.size()));
                directorySummary_->setToolTip(result.notices.join('\n'));
            }else directorySummary_->setToolTip(QString());
            rebuildSearchResults();
        } else if(!shuttingDown_) scanTimer_->start();
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([root,cancellation] {return indexWorkspace(root,cancellation);}));
}

void MainWindow::splitWorkspace() {
    if (tabs_.size() == 2) return;
    auto *pane = makePane();
    tabs_.append(pane);
    splitter_->addWidget(pane);
    splitter_->setStretchFactor(1, 1);
    splitter_->setSizes({700,700});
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
    const QString page=dark_?"#151c25":"#eef4f9",card=dark_?"#202b38":"#ffffff",text=dark_?"#e5edf5":"#26374a",muted=dark_?"#a3b3c6":"#74869a",line=dark_?"#344457":"#dce6ef",soft=dark_?"#2b3e52":"#e9f3fc",accent=dark_?"#8bc7f5":"#3185c8";
    QPalette palette=QApplication::style()->standardPalette();
    palette.setColor(QPalette::Window,QColor(page));palette.setColor(QPalette::WindowText,QColor(text));palette.setColor(QPalette::Base,QColor(card));palette.setColor(QPalette::Text,QColor(text));palette.setColor(QPalette::Button,QColor(soft));palette.setColor(QPalette::ButtonText,QColor(text));palette.setColor(QPalette::Highlight,QColor(accent));palette.setColor(QPalette::HighlightedText,Qt::white);
    setPalette(palette);
    setStyleSheet(QStringLiteral(R"(
        QMainWindow, QWidget#workbenchShell { background:%1; color:%3; }
        QWidget { font-family:'Noto Sans CJK SC'; font-size:12px; }
        QLabel { background:transparent; }
        QLabel#workbenchBrand { color:%7; font-size:28px; font-weight:700; }
        QLabel#secondaryText, QLabel#directorySummary { color:%4; font-size:11px; }
        QLabel#drawerTitle {font-size:18px;font-weight:600;}
        QMenuBar {background:%1;color:%3;padding:6px 14px;spacing:8px;}
        QMenuBar::item {padding:5px 12px;border-radius:8px;}
        QMenuBar::item:selected,QMenu::item:selected {background:%6;}
        QMenu {background:%2;color:%3;border:1px solid %5;padding:8px;}
        QMenu::item {padding:8px 22px;}
        QPushButton {background:%6;color:%3;border:1px solid transparent;border-radius:9px;padding:7px 12px;min-height:18px;}
        QPushButton:hover {border:1px solid %7;}
        QPushButton:pressed,QPushButton:checked {background:%7;color:%2;}
        QPushButton#accentButton {background:%7;color:white;font-weight:600;}
        QLineEdit,QSpinBox,QDoubleSpinBox,QComboBox {background:%2;color:%3;border:1px solid %5;border-radius:8px;padding:6px;selection-background-color:%7;}
        QComboBox::drop-down {border:0;width:20px;}
        QTabWidget::pane {background:%2;border:1px solid %5;border-radius:14px;top:3px;}
        QTabBar::tab {background:transparent;color:%4;border:0;border-radius:9px;padding:10px 16px;margin:0 4px 6px 0;}
        QTabBar::tab:selected {background:%2;color:%7;font-weight:600;}
        QTabBar::tab:hover {background:%6;}
        QTreeView {background:%2;color:%3;border:0;outline:0;padding:3px;}
        QTreeView::item {padding:7px 4px;border-radius:6px;}
        QTreeView::item:selected {background:%6;color:%7;}
        QTreeView::item:disabled {color:%4;}
        QPlainTextEdit,QTextBrowser {border:1px solid %5;border-radius:10px;padding:6px;}
        QWidget#directoryDrawer {background:%2;border:1px solid %5;border-radius:16px;}
        QPushButton#directoryEdgeHandle {background:%6;color:%7;border:1px solid %5;border-radius:10px;padding:0;font-weight:600;}
        QWidget#videoControlPanel {background:%2;border:1px solid %5;border-radius:14px;}
        QSlider::groove:horizontal {height:5px;background:%5;border-radius:2px;}
        QSlider::sub-page:horizontal {background:%7;border-radius:2px;}
        QSlider::handle:horizontal {background:%7;border:2px solid %2;width:12px;height:12px;margin:-5px 0;border-radius:7px;}
        QSplitter::handle {background:transparent;width:9px;}
        QScrollBar:vertical {background:transparent;width:9px;margin:3px;}
        QScrollBar::handle:vertical {background:%5;min-height:28px;border-radius:3px;}
        QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical {height:0;}
        QStatusBar {background:%1;color:%4;border:0;font-size:11px;}
    )").arg(page,card,text,muted,line,soft,accent));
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

void MainWindow::resizeEvent(QResizeEvent *event){QMainWindow::resizeEvent(event);if(drawer_)updateDrawerGeometry();}
void MainWindow::updateDrawerGeometry(){
    const int width=std::min(380,std::max(280,shell_->width()-48));
    const QRect geometry(drawerVisible_?shell_->width()-width-16:shell_->width()+12,10,width,std::max(200,shell_->height()-20));
    drawerAnimation_->stop();drawer_->setGeometry(geometry);
    drawerHandle_->setGeometry(shell_->width()-24,std::max(80,shell_->height()/2-42),24,84);
    drawerHandle_->raise();if(drawerVisible_)drawer_->raise();
}
void MainWindow::setDirectoryDrawerVisible(bool visible){
    if(drawerVisible_==visible)return;
    drawerVisible_=visible;drawerLeaveTime_=0;
    drawerAnimation_->stop();
    const int width=std::min(380,std::max(280,shell_->width()-48));
    const QRect target(visible?shell_->width()-width-16:shell_->width()+12,10,width,std::max(200,shell_->height()-20));
    if(visible){drawer_->show();drawer_->raise();}
    drawerAnimation_->setStartValue(drawer_->geometry());drawerAnimation_->setEndValue(target);drawerAnimation_->start();
    if(!visible){filter_->clearFocus();tree_->clearFocus();}
}
bool MainWindow::directoryDrawerVisible()const{return drawerVisible_;}
void MainWindow::trackDirectoryHover(){
    if(!isVisible() || isMinimized())return;
    const QPoint point=shell_->mapFromGlobal(QCursor::pos());
    const bool inside=shell_->rect().contains(point);
    if(inside && point.x()>=shell_->width()-28){setDirectoryDrawerVisible(true);drawerLeaveTime_=0;return;}
    const bool overDrawer=drawerVisible_ && drawer_->geometry().contains(point);
    if(overDrawer || drawerPin_->isChecked() || filter_->hasFocus()){drawerLeaveTime_=0;return;}
    if(drawerVisible_){if(!drawerLeaveTime_)drawerLeaveTime_=QDateTime::currentMSecsSinceEpoch();else if(QDateTime::currentMSecsSinceEpoch()-drawerLeaveTime_>550)setDirectoryDrawerVisible(false);}
}
