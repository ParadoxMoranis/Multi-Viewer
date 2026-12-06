#pragma once
#include "core.h"
#include <QPlainTextEdit>
#include <QSyntaxHighlighter>
#include <QFileSystemWatcher>
#include <QHash>
#include <QRegularExpression>
#include <QVector>
#include <atomic>
#include <memory>

class QTreeWidget;
class QTreeWidgetItem;
class QTextBrowser;
class QTimer;
class QPaintEvent;
class QResizeEvent;
class LineNumberGutter;
struct MarkdownRenderResult;

class LineNumberEdit final : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit LineNumberEdit(QWidget *parent = nullptr);
    int gutterWidth() const;
protected:
    void resizeEvent(QResizeEvent *event) override;
private:
    friend class LineNumberGutter;
    void paintGutter(QPaintEvent *event);
    void updateGutterGeometry();
    QWidget *gutter_;
};

class MarkdownHighlighter final : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit MarkdownHighlighter(QTextDocument *document);
protected:
    void highlightBlock(const QString &text) override;
private:
    QVector<QPair<QRegularExpression, QTextCharFormat>> formats_;
};

class MarkdownViewer final : public DocumentViewer {
    Q_OBJECT
public:
    MarkdownViewer(QString path, StateStore *state, QWidget *parent = nullptr);
    ~MarkdownViewer() override;
    bool save() override;
    bool exportTo(const QString &path) override;
    void shutdown() override;
    int cacheHits() const;
    static void prewarmWorkspace(const QString &directory);
signals:
    void previewReady();
    void renderError(const QString &message);
private slots:
    void scheduleRender();
    void jumpToHeading(QTreeWidgetItem *item, int column);
    void exportDialog();
    void assetsChanged(const QString &path);
private:
    void renderAsync();
    void publishPreview(quint64 generation, const MarkdownRenderResult &result);
    LineNumberEdit *editor_;
    QTreeWidget *outline_;
    QTextBrowser *preview_;
    QTimer *timer_;
    MarkdownHighlighter *highlighter_;
    QFileSystemWatcher *watcher_;
    std::shared_ptr<std::atomic_bool> stopping_;
    std::shared_ptr<std::atomic_bool> renderCancellation_;
    quint64 generation_ = 0;
    int hits_ = 0;
    bool rendering_ = false;
    bool pending_ = false;
    bool shuttingDown_ = false;
    bool exportActive_ = false;
};
