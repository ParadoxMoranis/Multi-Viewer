#include "pdf_viewer.h"
#include <QFile>
#include <QPushButton>
#include <QScrollBar>
#include <QPixmap>
#include <QPageSize>
#include <QComboBox>
#include <QScrollArea>
#include <QPdfDocumentRenderOptions>
#include <QMessageBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPdfPageNavigator>
#include <QShortcut>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <functional>
#include <stdexcept>
#include <utility>
#include <QPainter>
#include <QPdfLink>
#include <QSignalBlocker>

PdfViewer::PdfViewer(QString path, StateStore *state, QWidget *parent)
    : DocumentViewer(std::move(path), state, parent) {
    bookmarks_.setDocument(&document_);
    searchModel_.setDocument(&document_);
    if (document_.load(this->path()) != QPdfDocument::Error::None)
        throw std::runtime_error("Could not open PDF document");
    page_ = std::clamp(state->get(QStringLiteral("pdf:") + this->path() + QStringLiteral(":page"), 0).toInt(), 0, std::max(0, document_.pageCount() - 1));
    pool_.setMaxThreadCount(2);
    pool_.setExpiryTimeout(-1);
    auto *root = new QVBoxLayout(this);
    bookmark_ = new QComboBox(this);
    bookmark_->setObjectName(QStringLiteral("pdf.bookmarks"));
    bookmark_->addItem(tr("Document outline"));
    std::function<void(const QModelIndex &, int)> addBookmarks = [&](const QModelIndex &parent, int depth) {
        for (int row = 0; row < bookmarks_.rowCount(parent); ++row) {
            const auto index = bookmarks_.index(row, 0, parent);
            const QString title = index.data(static_cast<int>(QPdfBookmarkModel::Role::Title)).toString();
            bookmark_->addItem(QString(depth * 2, QChar(0x2002)) + (title.isEmpty() ? index.data(Qt::DisplayRole).toString() : title),
                               index.data(static_cast<int>(QPdfBookmarkModel::Role::Page)));
            addBookmarks(index, depth + 1);
        }
    };
    addBookmarks({}, 0);
    auto *bar = new QHBoxLayout;
    auto *previous = new QPushButton(tr("‹"), this);
    auto *next = new QPushButton(tr("›"), this);
    pageBox_ = new QSpinBox(this);
    pageBox_->setObjectName(QStringLiteral("pdf.page"));
    pageBox_->setRange(1, std::max(1, document_.pageCount()));
    pageBox_->setValue(page_ + 1);
    auto *count = new QLabel(tr("/ %1").arg(document_.pageCount()), this);
    zoomBox_ = new QComboBox(this);
    zoomBox_->setObjectName(QStringLiteral("pdf.zoom"));
    zoomBox_->addItems({"75%", "100%", "125%", "150%", tr("Fit width")});
    zoomBox_->setCurrentIndex(2);
    mode_ = new QComboBox(this);
    mode_->setObjectName(QStringLiteral("pdf.mode"));
    mode_->addItems({tr("Single page"), tr("Continuous")});
    query_ = new QLineEdit(this);
    query_->setObjectName(QStringLiteral("pdf.search"));
    query_->setPlaceholderText(tr("Search in document"));
    auto *find = new QPushButton(tr("Find"), this);
    auto *prevMatch = new QPushButton(tr("‹ Match"), this);
    auto *nextMatch = new QPushButton(tr("Match ›"), this);
    result_ = new QLabel(this);
    result_->setObjectName(QStringLiteral("pdf.searchResults"));
    stacked_ = new QStackedWidget(this);
    singleScroll_ = new QScrollArea(stacked_);
    singleScroll_->setWidgetResizable(true);
    singleScroll_->setAlignment(Qt::AlignCenter);
    single_ = new QLabel;
    single_->setObjectName(QStringLiteral("pdf.singlePage"));
    single_->setAlignment(Qt::AlignCenter);
    single_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    singleScroll_->setWidget(single_);
    scroll_ = new QScrollArea(stacked_);
    scroll_->setObjectName(QStringLiteral("pdf.continuousScroll"));
    scroll_->setWidgetResizable(true);
    scroll_->setAlignment(Qt::AlignHCenter);
    continuous_ = new QWidget;
    continuous_->setObjectName(QStringLiteral("pdf.continuousPages"));
    continuousLayout_ = new QVBoxLayout(continuous_);
    continuousLayout_->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    continuousLayout_->setContentsMargins(8, 8, 8, 8);
    continuousLayout_->setSpacing(12);
    scroll_->setWidget(continuous_);
    stacked_->addWidget(singleScroll_);
    stacked_->addWidget(scroll_);
    for (QWidget *widget : QList<QWidget *>{previous, pageBox_, count, next, zoomBox_, mode_}) bar->addWidget(widget);
    bar->addStretch();
    auto *searchBar = new QHBoxLayout;
    searchBar->addWidget(query_,1); searchBar->addWidget(find); searchBar->addWidget(prevMatch); searchBar->addWidget(nextMatch); searchBar->addWidget(result_);
    root->addWidget(bookmark_);
    root->addLayout(bar);
    root->addLayout(searchBar);
    root->addWidget(stacked_);
    connect(previous, &QPushButton::clicked, this, [this] { goToPage(page_ - 1); });
    connect(next, &QPushButton::clicked, this, [this] { goToPage(page_ + 1); });
    connect(pageBox_, &QSpinBox::valueChanged, this, [this](int p) { goToPage(p - 1); });
    connect(bookmark_, &QComboBox::currentIndexChanged, this, [this](int i) { selectBookmark(i); });
    connect(zoomBox_, &QComboBox::currentIndexChanged, this, [this](int i) { setZoomIndex(i); });
    connect(mode_, &QComboBox::currentIndexChanged, this, [this](int index) {
        ++generation_;
        stacked_->setCurrentIndex(index);
        if (index == 1 && pageLabels_.isEmpty()) {
            pageLabels_.reserve(document_.pageCount());
            for (int i = 0; i < document_.pageCount(); ++i) {
                auto *label = new QLabel(continuous_);
                label->setAlignment(Qt::AlignCenter);
                label->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
                pageLabels_.append(label);
                continuousLayout_->addWidget(label);
            }
            updatePageSizes();
        }
        renderCurrent();
    });
    connect(find, &QPushButton::clicked, this, [this] { search(); });
    connect(query_, &QLineEdit::returnPressed, this, [this] { search(); });
    connect(prevMatch, &QPushButton::clicked, this, [this] { moveSearch(-1); });
    connect(nextMatch, &QPushButton::clicked, this, [this] { moveSearch(1); });
    connect(scroll_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { updateVisiblePage(); });
    connect(singleScroll_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { updateVisiblePage(); });
    connect(&searchModel_, &QPdfSearchModel::countChanged, this, [this] {
        searchPages_.clear();
        for (int row = 0; row < searchModel_.count(); ++row) {
            const auto index = searchModel_.index(row, 0);
            searchPages_.append(searchModel_.data(index, static_cast<int>(QPdfSearchModel::Role::Page)).toInt());
        }
        searchCursor_ = searchPages_.isEmpty() ? -1 : 0;
        if (searchPages_.isEmpty()) result_->setText(tr("No matches"));
        else {
            result_->setText(tr("%1 matches — first on page %2").arg(searchPages_.size()).arg(searchPages_.first() + 1));
            updatePageSizes();
            goToPage(searchPages_.first());
        }
    });
    for (const auto &[key, step] : {std::pair{QStringLiteral("Left"), -1}, std::pair{QStringLiteral("Right"), 1}}) {
        auto *shortcut = new QShortcut(QKeySequence(key), this);
        connect(shortcut, &QShortcut::activated, this, [this, step] { goToPage(page_ + step); });
    }
    renderCurrent();
}

PdfViewer::~PdfViewer() { shutdown(); }
int PdfViewer::page() const { return page_; }
int PdfViewer::pageCount() const { return document_.pageCount(); }
qsizetype PdfViewer::cachedBytes() const { return cachedBytes_; }
int PdfViewer::cachedPageCount() const { return cache_.size(); }

quint64 PdfViewer::renderKey(int page, double scale) const {
    return (quint64(quint32(page)) << 32) | quint64(qBound(1, qRound(scale * 1000.0), 0x7fffffff));
}

void PdfViewer::goToPage(int page) {
    if (document_.pageCount() == 0 || closing_) return;
    page_ = std::clamp(page, 0, document_.pageCount() - 1);
    pageBox_->blockSignals(true);
    pageBox_->setValue(page_ + 1);
    pageBox_->blockSignals(false);
    state()->set(QStringLiteral("pdf:") + path() + QStringLiteral(":page"), page_);
    if (stacked_->currentIndex() == 0) {
        single_->clear();
        singleScroll_->verticalScrollBar()->setValue(0);
    } else if (page_ < pageLabels_.size()) {
        const QSignalBlocker blocked(scroll_->verticalScrollBar());
        scroll_->ensureWidgetVisible(pageLabels_[page_], 0, 80);
    }
    renderCurrent();
}

void PdfViewer::renderCurrent() {
    if (closing_ || document_.pageCount() == 0) return;
    const int first = stacked_->currentIndex() == 1 ? std::max(0, page_ - 1) : page_;
    const int last = stacked_->currentIndex() == 1 ? std::min(document_.pageCount() - 1, page_ + 1) : page_;
    QSet<quint64> keep;
    for (int p = first; p <= last; ++p) {
        const quint64 key = renderKey(p, zoom_);
        keep.insert(key);
        if (cache_.contains(key)) showRendered(p, cache_.value(key), zoom_);
        else renderPage(p, generation_);
    }
    if (stacked_->currentIndex() == 1) {
        for (int p = 0; p < pageLabels_.size(); ++p)
            if (p < first || p > last) pageLabels_[p]->clear();
    }
    for (auto it = cache_.begin(); it != cache_.end();) {
        if (!keep.contains(it.key())) { cachedBytes_ -= cacheBytes_.take(it.key()); it = cache_.erase(it); }
        else ++it;
    }
    while (cachedBytes_ > 48 * 1024 * 1024 && !cache_.isEmpty()) {
        auto it = cache_.begin();
        cachedBytes_ -= cacheBytes_.take(it.key());
        cache_.erase(it);
    }
}

void PdfViewer::renderPage(int page, quint64 generation) {
    const double scale = zoom_;
    const quint64 key = renderKey(page, scale);
    if (pending_.contains(key)) return;
    if (pending_.size() >= 6) return;
    pending_.insert(key);
    pendingGenerations_.insert(key, generation);
    QSize target = (document_.pagePointSize(page) * scale).toSize();
    target.setWidth(qBound(1, target.width(), 4096));
    target.setHeight(qBound(1, target.height(), 4096));
    const QString filename = path();
    auto *watcher = new QFutureWatcher<RenderResult>(this);
    connect(watcher, &QFutureWatcher<RenderResult>::finished, this, [this, watcher, key, generation] {
        const RenderResult result = watcher->result();
        if (pendingGenerations_.value(key) == generation) { pending_.remove(key); pendingGenerations_.remove(key); }
        if (!closing_ && result.generation == generation_ && result.key == key && !result.image.isNull() && std::abs(result.page-page_) <= (stacked_->currentIndex() == 1 ? 1 : 0)) {
            const qsizetype bytes = result.image.sizeInBytes();
            cachedBytes_ -= cacheBytes_.take(key);
            cache_.insert(key, result.image);
            cacheBytes_.insert(key, bytes);
            cachedBytes_ += bytes;
            showRendered(result.page, result.image, result.scale);
            renderCurrent();
        } else if (!closing_ && result.image.isNull() && result.generation == generation_) {
            emit statusMessage(tr("PDF page %1 could not be rendered").arg(result.page+1));
        } else if (!closing_) {
            QMetaObject::invokeMethod(this, [this] { renderCurrent(); }, Qt::QueuedConnection);
        }
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run(&pool_, [filename, page, target, key, generation, scale] {
        QPdfDocument isolated;
        if (isolated.load(filename) != QPdfDocument::Error::None) return RenderResult{key, generation, page, scale, {}};
        return RenderResult{key, generation, page, scale, isolated.render(page, target)};
    }));
}

void PdfViewer::showRendered(int page, const QImage &image, double) {
    if (image.isNull()) return;
    QPixmap pixmap = QPixmap::fromImage(image);
    if (!query_->text().isEmpty()) {
        QPainter painter(&pixmap);
        painter.setPen(Qt::NoPen); painter.setBrush(QColor(255, 210, 0, 110));
        const QSizeF points = document_.pagePointSize(page);
        const double xScale = image.width()/points.width(), yScale = image.height()/points.height();
        for (const QPdfLink &match : searchModel_.resultsOnPage(page)) for (const QRectF &rect : match.rectangles())
            painter.drawRect(QRectF(rect.x()*xScale,rect.y()*yScale,rect.width()*xScale,rect.height()*yScale));
    }
    if (page == page_ && stacked_->currentIndex() == 0) {
        single_->setPixmap(pixmap);
        single_->resize(pixmap.size());
    }
    if (stacked_->currentIndex() == 1 && page >= 0 && page < pageLabels_.size()) {
        pageLabels_[page]->setPixmap(pixmap);
        pageLabels_[page]->resize(pixmap.size());
    }
}

void PdfViewer::updateVisiblePage() {
    if (closing_ || document_.pageCount() == 0) return;
    if (stacked_->currentIndex() == 0) return;
    const int y = scroll_->verticalScrollBar()->value();
    for (int i = 0; i < pageLabels_.size(); ++i) {
        const auto *label = pageLabels_[i];
        if (label->y() + label->height() > y) {
            if (page_ != i) {
                page_ = i;
                pageBox_->blockSignals(true); pageBox_->setValue(i + 1); pageBox_->blockSignals(false);
                state()->set(QStringLiteral("pdf:") + path() + QStringLiteral(":page"), i);
                renderCurrent();
            }
            break;
        }
    }
}

void PdfViewer::updatePageSizes() {
    for (int i = 0; i < pageLabels_.size(); ++i) {
        QSize size = (document_.pagePointSize(i) * zoom_).toSize();
        size.setWidth(qBound(1, size.width(), 4096));
        size.setHeight(qBound(1, size.height(), 4096));
        pageLabels_[i]->setFixedSize(size);
        pageLabels_[i]->setStyleSheet(searchPages_.contains(i) ? QStringLiteral("background:#fff3a0;border:2px solid #d39b00") : QString());
    }
}

void PdfViewer::setZoomIndex(int index) {
    fitWidth_ = index == 4;
    zoom_ = index == 0 ? .75 : index == 1 ? 1. : index == 2 ? 1.25 : index == 3 ? 1.5 : std::max(1, (stacked_->currentIndex() == 1 ? scroll_->viewport()->width() : singleScroll_->viewport()->width()) - 32) / std::max(1., document_.pagePointSize(page_).width());
    ++generation_;
    cache_.clear(); cacheBytes_.clear(); cachedBytes_ = 0;
    updatePageSizes();
    renderCurrent();
}


void PdfViewer::resizeEvent(QResizeEvent *event) {
    DocumentViewer::resizeEvent(event);
    if (!fitWidth_ || closing_) return;
    const double width = std::max(1, stacked_->currentIndex() == 1 ? scroll_->viewport()->width() - 32 : singleScroll_->viewport()->width() - 32);
    const double pageWidth = std::max(1.0, document_.pagePointSize(page_).width());
    const double nextScale = width / pageWidth;
    if (qAbs(nextScale - zoom_) < 0.01) return;
    zoom_ = nextScale;
    ++generation_;
    cache_.clear(); cacheBytes_.clear(); cachedBytes_ = 0;
    updatePageSizes();
    renderCurrent();
}
void PdfViewer::search() {
    const QString text = query_->text().trimmed();
    if (text.isEmpty()) { searchModel_.setSearchString(QString()); searchPages_.clear(); result_->clear(); updatePageSizes(); renderCurrent(); return; }
    result_->setText(tr("Searching…"));
    searchModel_.setSearchString(text);
}

void PdfViewer::moveSearch(int direction) {
    if (searchPages_.isEmpty()) return;
    searchCursor_ = (searchCursor_ + direction + searchPages_.size()) % searchPages_.size();
    result_->setText(tr("%1 of %2 — page %3").arg(searchCursor_ + 1).arg(searchPages_.size()).arg(searchPages_[searchCursor_] + 1));
    goToPage(searchPages_[searchCursor_]);
}

bool PdfViewer::exportTo(const QString &destination) {
    QFile file(path());
    if (!file.open(QIODevice::ReadOnly)) return false;
    return atomicWrite(destination, file.readAll());
}

void PdfViewer::shutdown() {
    if (closing_) return;
    closing_ = true;
    ++generation_;
    pool_.clear();
    pool_.waitForDone();
}

void PdfViewer::selectBookmark(int index) {
    if (index > 0) goToPage(bookmark_->currentData().toInt());
}
