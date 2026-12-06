#pragma once
#include "core.h"
#include <atomic>
#include <memory>
#include <QMainWindow>

class QLineEdit;
class QSplitter;
class QTabWidget;
class QTreeView;
class QLabel;
class QStandardItemModel;
class QFutureWatcherBase;
class QFileSystemWatcher;
class QTimer;
class QPropertyAnimation;
class QPushButton;
class QElapsedTimer;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
    void openDocument(const QString &path, int pane = -1);
    void openWorkspace(const QString &directory);
    void splitWorkspace();
    int paneCount() const;
    int tabCount(int pane) const;
    QString workspace() const;
    StateStore *stateStore();
    void setDirectoryDrawerVisible(bool visible);
    bool directoryDrawerVisible() const;
protected:
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
private:
    QTabWidget *makePane();
    QTabWidget *activePane() const;
    DocumentViewer *activeDocument() const;
    DocumentViewer *createViewer(const QString &path, QWidget *parent);
    bool permitClose(DocumentViewer *viewer);
    void closeTab(QTabWidget *pane, int index);
    void moveTab();
    void persistSession();
    void applyTheme();
    void browseWorkspace();
    void filterWorkspace(const QString &text);
    void openFromTree(const QModelIndex &index);
    void toggleTheme();
    void showError(const QString &message);
    QList<QTabWidget *> tabs_;
    StateStore state_;
    QSplitter *splitter_;
    QTreeView *tree_;
    QStandardItemModel *model_;
    QStandardItemModel *searchModel_;
    QStringList workspaceFiles_;
    quint64 workspaceGeneration_ = 0;
    QFileSystemWatcher *directoryWatcher_;
    QTimer *scanTimer_;
    bool scanning_ = false;
    void scanWorkspace();
    QWidget *shell_=nullptr;
    QWidget *drawer_=nullptr;
    QPushButton *drawerHandle_;
    QPushButton *drawerPin_;
    QLabel *directorySummary_;
    QLabel *workspaceLabel_;
    QPropertyAnimation *drawerAnimation_;
    QTimer *hoverTimer_;
    qint64 drawerLeaveTime_ = 0;
    bool drawerVisible_ = false;
    std::shared_ptr<std::atomic_bool> scanCancellation_;
    void updateDrawerGeometry();
    void trackDirectoryHover();
    void rebuildSearchResults();
    QLineEdit *filter_;
    QLabel *status_;
    QString workspace_;
    bool dark_ = false;
    bool restoring_ = true;
    bool shuttingDown_ = false;
    int activePane_ = 0;
};
