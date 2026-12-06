#pragma once
#include "core.h"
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
protected:
    void closeEvent(QCloseEvent *event) override;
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
    void rebuildSearchResults();
    QLineEdit *filter_;
    QLabel *status_;
    QString workspace_;
    bool dark_ = false;
    bool restoring_ = true;
    bool shuttingDown_ = false;
    int activePane_ = 0;
};
