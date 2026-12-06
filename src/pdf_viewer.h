#pragma once
#include "core.h"
#include <QPdfDocument>
#include <QPdfBookmarkModel>
#include <QPdfSearchModel>
#include <QThreadPool>
#include <QHash>
#include <QImage>
#include <QSet>
#include <QVector>

class QLabel;
class QLineEdit;
class QSpinBox;
class QComboBox;
class QScrollArea;
class QVBoxLayout;
class QStackedWidget;
class QFutureWatcherBase;

class PdfViewer final : public DocumentViewer {
public:
    PdfViewer(QString path, StateStore *state, QWidget *parent = nullptr);
    ~PdfViewer() override;
    int page() const;
    int pageCount() const;
    qsizetype cachedBytes() const;
    int cachedPageCount() const;
    void goToPage(int page);
    void shutdown() override;
    bool exportTo(const QString &path) override;
private:
    struct RenderResult { quint64 key; quint64 generation; int page; double scale; QImage image; };
    void renderCurrent();
    void renderPage(int page, quint64 generation);
    void showRendered(int page, const QImage &image, double scale);
    void updateVisiblePage();
    void updatePageSizes();
    void resizeEvent(QResizeEvent *event) override;
    void setZoomIndex(int index);
    void search();
    void moveSearch(int direction);
    void selectBookmark(int index);
    quint64 renderKey(int page, double scale) const;
    QPdfDocument document_;
    QPdfBookmarkModel bookmarks_;
    QPdfSearchModel searchModel_;
    QThreadPool pool_;
    QHash<quint64, QImage> cache_;
    QHash<quint64, qsizetype> cacheBytes_;
    QSet<quint64> pending_;
    QHash<quint64, quint64> pendingGenerations_;
    qsizetype cachedBytes_ = 0;
    quint64 generation_ = 0;
    QVector<int> searchPages_;
    int searchCursor_ = -1;
    int page_ = 0;
    double zoom_ = 1.25;
    QStackedWidget *stacked_ = nullptr;
    QLabel *single_ = nullptr;
    QScrollArea *scroll_ = nullptr;
    QScrollArea *singleScroll_ = nullptr;
    QWidget *continuous_ = nullptr;
    QVBoxLayout *continuousLayout_ = nullptr;
    QVector<QLabel *> pageLabels_;
    QComboBox *bookmark_ = nullptr;
    QComboBox *zoomBox_ = nullptr;
    QComboBox *mode_ = nullptr;
    QLineEdit *query_ = nullptr;
    QLabel *result_ = nullptr;
    QSpinBox *pageBox_ = nullptr;
    bool fitWidth_ = false;
    bool closing_ = false;
};
