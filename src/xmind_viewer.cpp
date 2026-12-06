#include "xmind_viewer.h"
#include <QApplication>
#include <QComboBox>
#include <QCryptographicHash>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFocusEvent>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsTextItem>
#include <QHBoxLayout>
#include <QImageWriter>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLockFile>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollBar>
#include <QSvgGenerator>
#include <QTemporaryFile>
#include <QTextDocument>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <zip.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <stdexcept>

namespace {
QByteArray digest(const QByteArray &bytes) {
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}

bool fail(QString *error, const QString &message) {
    if (error) *error = message;
    return false;
}

QString localName(const QDomElement &element) {
    return element.localName().isEmpty() ? element.tagName().section(':', -1) : element.localName();
}

QDomElement directElement(const QDomElement &parent, const QString &name) {
    for (auto child = parent.firstChildElement(); !child.isNull(); child = child.nextSiblingElement())
        if (localName(child) == name) return child;
    return {};
}

QDomElement newElement(QDomDocument &document, const QDomElement &parent, const QString &name) {
    const QString qualified = parent.prefix().isEmpty() ? name : parent.prefix() + ':' + name;
    return parent.namespaceURI().isEmpty() ? document.createElement(qualified)
                                         : document.createElementNS(parent.namespaceURI(), qualified);
}

class MindGraphicsView final : public QGraphicsView {
public:
    MindGraphicsView(QGraphicsScene *scene, QWidget *parent) : QGraphicsView(scene, parent) {
        setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        setTransformationAnchor(NoAnchor);
        setResizeAnchor(AnchorViewCenter);
        setDragMode(RubberBandDrag);
    }
protected:
    void wheelEvent(QWheelEvent *event) override {
        const qreal delta = !event->pixelDelta().isNull() ? event->pixelDelta().y() * 3.0 : event->angleDelta().y();
        if (!delta) { event->accept(); return; }
        const QPointF anchor = mapToScene(event->position().toPoint());
        const qreal current = transform().m11();
        const qreal target = std::clamp(current * std::exp(delta * 0.0015), 0.04, 8.0);
        scale(target / current, target / current);
        const QPointF offset = mapToScene(event->position().toPoint()) - anchor;
        translate(offset.x(), offset.y());
        event->accept();
    }
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && !itemAt(event->position().toPoint()))) {
            panning_ = true;
            last_ = event->position().toPoint();
            viewport()->setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }
        QGraphicsView::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        if (panning_) {
            const QPoint next = event->position().toPoint();
            const QPoint delta = next - last_;
            horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
            verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
            last_ = next;
            event->accept();
            return;
        }
        QGraphicsView::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (panning_) {
            panning_ = false;
            viewport()->unsetCursor();
            event->accept();
            return;
        }
        QGraphicsView::mouseReleaseEvent(event);
    }
private:
    bool panning_ = false;
    QPoint last_;
};
}

class EditableTopicItem final : public QGraphicsTextItem {
public:
    EditableTopicItem(std::shared_ptr<XMindNode> node, XMindViewer *owner)
        : QGraphicsTextItem(node->title), node_(std::move(node)), owner_(owner) {
        setTextInteractionFlags(Qt::NoTextInteraction);
        setFlags(ItemIsSelectable | ItemIsMovable | ItemIsFocusable);
        setFont(QFont(QStringLiteral("Noto Sans CJK SC"), 10, QFont::DemiBold));
        setTextWidth(210);
        setDefaultTextColor(QColor("#202b39"));
        connect(document(), &QTextDocument::contentsChanged, owner_, [this] {
            const QString text = toPlainText();
            if (node_->title != text) {
                node_->title = text;
                owner_->markDirty();
            }
        });
    }
    void commit() {
        setTextInteractionFlags(Qt::NoTextInteraction);
        setFlag(ItemIsMovable);
        clearFocus();
    }
    void edit() {
        setFlag(ItemIsMovable, false);
        setTextInteractionFlags(Qt::TextEditorInteraction);
        setFocus(Qt::OtherFocusReason);
    }
    QRectF boundingRect() const override {
        return QGraphicsTextItem::boundingRect().adjusted(-10, -7, 10, 7);
    }
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget) override {
        painter->setPen(QPen(isSelected() ? QColor("#2474bd") : QColor("#8697ad"), isSelected() ? 2 : 1));
        painter->setBrush(node_->parent.expired() ? QColor("#edf3fa") : Qt::white);
        painter->drawRoundedRect(boundingRect().adjusted(1, 1, -1, -1), 7, 7);
        QGraphicsTextItem::paint(painter, option, widget);
        if (node_->collapsed && !node_->children.isEmpty()) {
            painter->setPen(QColor("#2474bd"));
            painter->drawText(boundingRect().adjusted(0, 0, -3, -1), Qt::AlignRight | Qt::AlignBottom, QStringLiteral("+%1").arg(node_->children.size()));
        }
    }
protected:
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event) override {
        edit();
        QGraphicsTextItem::mouseDoubleClickEvent(event);
    }
    void focusOutEvent(QFocusEvent *event) override {
        setTextInteractionFlags(Qt::NoTextInteraction);
        setFlag(ItemIsMovable);
        QGraphicsTextItem::focusOutEvent(event);
    }
    void keyPressEvent(QKeyEvent *event) override {
        if (textInteractionFlags() & Qt::TextEditable) {
            if (event->key() == Qt::Key_Escape || event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
                commit();
                QTimer::singleShot(0, owner_, [owner = owner_] { owner->rebuild(); });
                event->accept();
                return;
            }
            if (event->key() == Qt::Key_Tab) {
                commit();
                QTimer::singleShot(0, owner_, [owner = owner_] { owner->addChild(); });
                event->accept();
                return;
            }
        }
        QGraphicsTextItem::keyPressEvent(event);
    }
    void mousePressEvent(QGraphicsSceneMouseEvent *event) override {
        start_ = pos();
        QGraphicsTextItem::mousePressEvent(event);
    }
    void mouseReleaseEvent(QGraphicsSceneMouseEvent *event) override {
        QGraphicsTextItem::mouseReleaseEvent(event);
        if (pos() != start_ && !(textInteractionFlags() & Qt::TextEditable)) {
            const auto node = node_;
            const auto point = event->scenePos();
            QTimer::singleShot(0, owner_, [owner = owner_, node, point] { owner->reparent(node, point); });
        }
    }
private:
    std::shared_ptr<XMindNode> node_;
    XMindViewer *owner_;
    QPointF start_;
};

XMindDocument::XMindDocument(QString path) : path_(QFileInfo(std::move(path)).absoluteFilePath()) {
    QString error;
    if (!readArchive(&error)) throw std::runtime_error(error.toStdString());
}
QString XMindDocument::path() const { return path_; }
int XMindDocument::sheetCount() const { return sheets_.size(); }
QString XMindDocument::sheetTitle(int index) const { return sheets_.at(index).title; }
void XMindDocument::selectSheet(int index) {
    if (index < 0 || index >= sheets_.size()) throw std::out_of_range("XMind sheet index");
    sheet_ = index;
}
int XMindDocument::selectedSheet() const { return sheet_; }
std::shared_ptr<XMindNode> XMindDocument::root() const { return sheets_.at(sheet_).root; }
QList<std::shared_ptr<XMindNode>> XMindDocument::children(const std::shared_ptr<XMindNode> &node) const {
    return node->collapsed ? QList<std::shared_ptr<XMindNode>>{} : node->children;
}
void XMindDocument::markDirty() { dirty_ = true; }
bool XMindDocument::dirty() const { return dirty_; }

bool XMindDocument::readArchive(QString *error) {
    QFile file(path_);
    if (!file.open(QIODevice::ReadOnly)) return fail(error, file.errorString());
    archiveBytes_ = file.readAll();
    if (file.error() != QFileDevice::NoError) return fail(error, file.errorString());
    identity_ = digest(archiveBytes_);
    zip_error_t zipError;
    zip_error_init(&zipError);
    zip_source_t *source = zip_source_buffer_create(archiveBytes_.constData(), archiveBytes_.size(), 0, &zipError);
    zip_t *archive = source ? zip_open_from_source(source, ZIP_RDONLY, &zipError) : nullptr;
    if (!archive) {
        const QString message = QString::fromUtf8(zip_error_strerror(&zipError));
        if (source) zip_source_free(source);
        zip_error_fini(&zipError);
        return fail(error, message);
    }
    zip_error_fini(&zipError);
    // Modern archives sometimes also contain a compatibility XML document.
    zip_int64_t index = zip_name_locate(archive, "content.json", 0);
    json_ = index >= 0;
    if (index < 0) index = zip_name_locate(archive, "content.xml", 0);
    if (index < 0) {
        zip_discard(archive);
        return fail(error, QStringLiteral("XMind ZIP has neither content.json nor content.xml"));
    }
    contentName_ = json_ ? QByteArray("content.json") : QByteArray("content.xml");
    zip_stat_t stat;
    zip_stat_init(&stat);
    if (zip_stat_index(archive, index, 0, &stat) < 0 || stat.size > 64 * 1024 * 1024) {
        zip_discard(archive);
        return fail(error, QStringLiteral("XMind content is unreadable or exceeds 64 MiB"));
    }
    QByteArray bytes(static_cast<qsizetype>(stat.size), Qt::Uninitialized);
    zip_file_t *entry = zip_fopen_index(archive, index, 0);
    zip_uint64_t offset = 0;
    while (entry && offset < stat.size) {
        const zip_int64_t amount = zip_fread(entry, bytes.data() + offset, stat.size - offset);
        if (amount <= 0) break;
        offset += amount;
    }
    const bool complete = entry && offset == stat.size;
    const int closeResult = entry ? zip_fclose(entry) : -1;
    zip_discard(archive);
    if (!complete || closeResult < 0) return fail(error, QStringLiteral("Incomplete or corrupt XMind content entry"));
    if (!json_) return loadXml(bytes, error);
    QJsonParseError parseError;
    originalJson_ = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError) return fail(error, parseError.errorString());
    const QJsonArray array = originalJson_.isArray() ? originalJson_.array() : originalJson_.object().value("sheets").toArray();
    if (array.isEmpty()) return fail(error, QStringLiteral("XMind document contains no sheets"));
    for (const auto &value : array) {
        Sheet sheet;
        sheet.original = value.toObject();
        sheet.title = sheet.original.value("title").toString(QStringLiteral("Sheet %1").arg(sheets_.size() + 1));
        const auto topic = sheet.original.value("rootTopic").toObject();
        if (topic.isEmpty()) return fail(error, QStringLiteral("XMind sheet has no rootTopic"));
        sheet.root = parseJsonNode(topic, {});
        sheets_.append(std::move(sheet));
    }
    return true;
}

std::shared_ptr<XMindNode> XMindDocument::parseJsonNode(const QJsonObject &object, const std::shared_ptr<XMindNode> &parent) {
    auto node = std::make_shared<XMindNode>();
    node->id = object.value("id").toString();
    node->title = object.value("title").toString(object.value("plainContent").toString());
    node->parent = parent;
    node->extras = object.toVariantMap();
    node->originalJsonNode = object;
    node->collapsed = object.value("branch").toString() == "folded";
    const auto attached = object.value("children").toObject().value("attached").toArray();
    for (const auto &item : attached) {
        const auto record = item.toObject();
        const bool wrapped = record.value("topic").isObject();
        auto child = parseJsonNode(wrapped ? record.value("topic").toObject() : record, node);
        child->wrapped = wrapped;
        if (wrapped) child->wrapper = record;
        node->children.append(std::move(child));
    }
    return node;
}

bool XMindDocument::loadXml(const QByteArray &xml, QString *error) {
    const auto parsed = originalXml_.setContent(xml, QDomDocument::ParseOptions(QDomDocument::ParseOption::UseNamespaceProcessing) | QDomDocument::ParseOption::PreserveSpacingOnlyNodes);
    if (!parsed) return fail(error, parsed.errorMessage);
    std::function<std::shared_ptr<XMindNode>(const QDomElement &, const std::shared_ptr<XMindNode> &)> parseTopic;
    parseTopic = [&](const QDomElement &element, const std::shared_ptr<XMindNode> &parent) {
        auto node = std::make_shared<XMindNode>();
        node->originalXml = element;
        node->id = element.attribute("id");
        node->title = directElement(element, "title").text();
        node->parent = parent;
        node->collapsed = element.attribute("branch") == "folded";
        const auto children = directElement(element, "children");
        for (auto group = children.firstChildElement(); !group.isNull(); group = group.nextSiblingElement()) {
            if (localName(group) != "topics" || (!group.attribute("type").isEmpty() && group.attribute("type") != "attached")) continue;
            for (auto child = group.firstChildElement(); !child.isNull(); child = child.nextSiblingElement())
                if (localName(child) == "topic") node->children.append(parseTopic(child, node));
        }
        return node;
    };
    for (auto element = originalXml_.documentElement().firstChildElement(); !element.isNull(); element = element.nextSiblingElement()) {
        if (localName(element) != "sheet") continue;
        const auto topic = directElement(element, "topic");
        if (topic.isNull()) return fail(error, QStringLiteral("Legacy XMind sheet has no root topic"));
        Sheet sheet;
        sheet.originalXml = element;
        sheet.title = directElement(element, "title").text();
        if (sheet.title.isEmpty()) sheet.title = element.attribute("title", QStringLiteral("Sheet %1").arg(sheets_.size() + 1));
        sheet.root = parseTopic(topic, {});
        sheets_.append(std::move(sheet));
    }
    return !sheets_.isEmpty() || fail(error, QStringLiteral("Legacy XMind document contains no sheets"));
}

std::shared_ptr<XMindNode> XMindDocument::addChild(const std::shared_ptr<XMindNode> &parent, const QString &title) {
    if (!parent || title.trimmed().isEmpty()) return {};
    auto node = std::make_shared<XMindNode>();
    node->id = QUuid::createUuid().toString(QUuid::Id128);
    node->title = title;
    node->parent = parent;
    parent->children.append(node);
    parent->collapsed = false;
    dirty_ = true;
    return node;
}
std::shared_ptr<XMindNode> XMindDocument::addSibling(const std::shared_ptr<XMindNode> &node, const QString &title) {
    if (!node) return {};
    const auto parent = node->parent.lock();
    if (!parent || title.trimmed().isEmpty()) return {};
    auto sibling = addChild(parent, title);
    parent->children.removeLast();
    parent->children.insert(parent->children.indexOf(node) + 1, sibling);
    return sibling;
}
bool XMindDocument::remove(const std::shared_ptr<XMindNode> &node) {
    const auto parent = node ? node->parent.lock() : nullptr;
    if (!parent) return false;
    const bool removed = parent->children.removeOne(node);
    if (removed) { node->parent.reset(); dirty_ = true; }
    return removed;
}

QJsonObject XMindDocument::writeJsonNode(const std::shared_ptr<XMindNode> &node, const QJsonObject &old) const {
    QJsonObject result = node->originalJsonNode;
    for (auto it = old.begin(); it != old.end(); ++it)
        if (!result.contains(it.key())) result.insert(it.key(), it.value());
    if (!result.contains("id") && !node->id.isEmpty()) result.insert("id", node->id);
    const QString previous = result.value("title").toString(result.value("plainContent").toString());
    if (!result.contains("title") && !result.contains("plainContent")) result.insert("title", node->title);
    else if (node->title != previous) {
        if (result.contains("title")) result.insert("title", node->title);
        if (result.contains("plainContent")) result.insert("plainContent", node->title);
    }
    if (node->collapsed != (result.value("branch").toString() == "folded"))
        result.insert("branch", node->collapsed ? "folded" : "expanded");
    QJsonObject children = result.value("children").toObject();
    QJsonArray attached;
    for (const auto &child : node->children) {
        const auto topic = writeJsonNode(child, child->originalJsonNode);
        if (child->wrapped) {
            QJsonObject wrapper = child->wrapper;
            wrapper.insert("topic", topic);
            attached.append(wrapper);
        } else attached.append(topic);
    }
    if (!attached.isEmpty() || children.contains("attached")) {
        children.insert("attached", attached);
        result.insert("children", children);
    }
    return result;
}

QByteArray XMindDocument::writeXml() const {
    QDomDocument document = originalXml_.cloneNode(true).toDocument();
    std::function<QDomElement(const std::shared_ptr<XMindNode> &, const QDomElement &)> topic;
    topic = [&](const std::shared_ptr<XMindNode> &node, const QDomElement &parent) {
        QDomElement element = node->originalXml.isNull() ? newElement(document, parent, "topic")
            : document.importNode(node->originalXml, true).toElement();
        if (!node->id.isEmpty()) element.setAttribute("id", node->id);
        auto title = directElement(element, "title");
        if (title.isNull()) { title = newElement(document, element, "title"); element.appendChild(title); }
        if (title.text() != node->title) {
            while (!title.firstChild().isNull()) title.removeChild(title.firstChild());
            title.appendChild(document.createTextNode(node->title));
        }
        if (node->collapsed != (element.attribute("branch") == "folded")) element.setAttribute("branch", node->collapsed ? "folded" : "expanded");
        auto children = directElement(element, "children");
        QDomElement attached;
        for (auto group = children.firstChildElement(); !group.isNull(); group = group.nextSiblingElement()) {
            if (localName(group) != "topics" || (!group.attribute("type").isEmpty() && group.attribute("type") != "attached")) continue;
            if (attached.isNull()) attached = group;
            for (auto child = group.firstChildElement(); !child.isNull();) {
                const QDomElement next = child.nextSiblingElement();
                if (child.isElement() && localName(child.toElement()) == "topic") group.removeChild(child);
                child = next;
            }
        }
        if (!node->children.isEmpty()) {
            if (children.isNull()) { children = newElement(document, element, "children"); element.appendChild(children); }
            if (attached.isNull()) {
                attached = newElement(document, children, "topics");
                attached.setAttribute("type", "attached");
                children.appendChild(attached);
            }
            for (const auto &child : node->children) attached.appendChild(topic(child, attached));
        }
        return element;
    };
    int index = 0;
    auto root = document.documentElement();
    for (auto element = root.firstChildElement(); !element.isNull(); element = element.nextSiblingElement()) {
        if (localName(element) != "sheet") continue;
        const auto &sheet = sheets_.at(index++);
        element.replaceChild(topic(sheet.root, element), directElement(element, "topic"));
    }
    return document.toByteArray(-1);
}

QByteArray XMindDocument::content() const {
    if (!json_) return writeXml();
    QJsonArray array;
    for (const auto &sheet : sheets_) {
        QJsonObject object = sheet.original;
        object.insert("title", sheet.title);
        object.insert("rootTopic", writeJsonNode(sheet.root, sheet.root->originalJsonNode));
        array.append(object);
    }
    if (originalJson_.isArray()) return QJsonDocument(array).toJson(QJsonDocument::Indented);
    QJsonObject envelope = originalJson_.object();
    envelope.insert("sheets", array);
    return QJsonDocument(envelope).toJson(QJsonDocument::Indented);
}

QByteArray XMindDocument::serialize(QString *error) const {
    if (error) error->clear();
    QFile input(path_);
    if (!input.open(QIODevice::ReadOnly)) { fail(error, input.errorString()); return {}; }
    const QByteArray current = input.readAll();
    if (input.error() != QFileDevice::NoError) { fail(error, input.errorString()); return {}; }
    if (digest(current) != identity_) { fail(error, QStringLiteral("XMind file changed outside the application")); return {}; }
    QTemporaryFile temporary(QFileInfo(path_).absolutePath() + QStringLiteral("/.xmind-XXXXXX"));
    if (!temporary.open() || temporary.write(archiveBytes_) != archiveBytes_.size() || !temporary.flush()) {
        fail(error, temporary.errorString()); return {};
    }
    const QString temporaryPath = temporary.fileName();
    temporary.setAutoRemove(false);
    temporary.close();
    int zipError = 0;
    zip_t *archive = zip_open(temporaryPath.toUtf8().constData(), 0, &zipError);
    if (!archive) { fail(error, QStringLiteral("Cannot open temporary XMind ZIP (%1)").arg(zipError)); return {}; }
    // Replace one entry in a copy of the archive: libzip retains all other compressed
    // resources, comments, timestamps, permissions and extra fields. Keep this buffer
    // alive until zip_close has consumed it; libzip does not own its storage.
    const QByteArray replacement = content();
    zip_source_t *source = zip_source_buffer(archive, replacement.constData(), replacement.size(), 0);
    const auto index = zip_name_locate(archive, contentName_.constData(), 0);
    if (!source || index < 0 || zip_file_replace(archive, index, source, 0) < 0) {
        fail(error, QString::fromUtf8(zip_strerror(archive)));
        if (source) zip_source_free(source);
        zip_discard(archive);
        return {};
    }
    if (zip_close(archive) < 0) {
        fail(error, QString::fromUtf8(zip_strerror(archive)));
        zip_discard(archive);
        return {};
    }
    QFile written(temporaryPath);
    if (!written.open(QIODevice::ReadOnly)) { fail(error, written.errorString()); QFile::remove(temporaryPath); return {}; }
    const QByteArray result = written.readAll();
    if (written.error() != QFileDevice::NoError) { fail(error, written.errorString()); QFile::remove(temporaryPath); return {}; }
    written.close();
    QFile::remove(temporaryPath);
    return result;
}

bool XMindDocument::save(QString *error) {
    if (error) error->clear();
    QLockFile lock(path_ + QStringLiteral(".workbench.lock"));
    if (!lock.tryLock(0)) return fail(error, QStringLiteral("Another process is saving this XMind document"));
    const QByteArray archive = serialize(error);
    if (archive.isEmpty()) return false;
    auto unchanged = [&] {
        QFile input(path_);
        if (!input.open(QIODevice::ReadOnly)) return fail(error, input.errorString());
        const QByteArray bytes = input.readAll();
        if (input.error() != QFileDevice::NoError) return fail(error, input.errorString());
        return digest(bytes) == identity_ || fail(error, QStringLiteral("XMind file changed outside the application; save cancelled"));
    };
    QSaveFile output(path_);
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly) || output.write(archive) != archive.size()) return fail(error, output.errorString());
    QByteArray previousBytes;
    QFile previousInput(path_);
    if (!previousInput.open(QIODevice::ReadOnly)) return fail(error, previousInput.errorString());
    previousBytes = previousInput.readAll();
    if (previousInput.error() != QFileDevice::NoError) return fail(error, previousInput.errorString());
    if (digest(previousBytes) != identity_) return fail(error, QStringLiteral("XMind file changed outside the application; save cancelled"));
    previousInput.close();
    if (!atomicWrite(path_ + QStringLiteral(".bak"), previousBytes, error)) return false;
    if (!unchanged()) return false;
    if (!output.commit()) return fail(error, output.errorString());
    for (auto &sheet : sheets_) {
        sheet.original.insert("title", sheet.title);
        std::function<void(const std::shared_ptr<XMindNode> &)> refresh = [&](const auto &node) {
            node->originalJsonNode = writeJsonNode(node, node->originalJsonNode);
            for (const auto &child : node->children) refresh(child);
        };
        refresh(sheet.root);
        sheet.original.insert("rootTopic", sheet.root->originalJsonNode);
    }
    archiveBytes_ = archive;
    identity_ = digest(archive);
    dirty_ = false;
    return true;
}

QString XMindDocument::outline() const {
    QString result;
    std::function<void(const std::shared_ptr<XMindNode> &, int)> visit = [&](const auto &node, int depth) {
        QString title = node->title;
        title.replace('\n', QStringLiteral(" "));
        result += QString(depth * 2, QLatin1Char(' ')) + QStringLiteral("- ") + title + '\n';
        for (const auto &child : node->children) visit(child, depth + 1);
    };
    visit(root(), 0);
    return result;
}

XMindViewer::XMindViewer(QString path, StateStore *state, QWidget *parent)
    : DocumentViewer(std::move(path), state, parent), model_(this->path()), scene_(new QGraphicsScene(this)),
      view_(new MindGraphicsView(scene_, this)), sheet_(new QComboBox(this)) {
    for (int i = 0; i < model_.sheetCount(); ++i) sheet_->addItem(model_.sheetTitle(i), i);
    connect(sheet_, &QComboBox::currentIndexChanged, this, &XMindViewer::sheetChanged);
    auto *saveButton = new QPushButton(tr("Save safely"), this);
    connect(saveButton, &QPushButton::clicked, this, [this] {
        if (!save()) QMessageBox::critical(this, tr("XMind save failed"), tr("Could not safely replace the XMind file. See the status message for details."));
    });
    auto *bar = new QHBoxLayout;
    bar->addWidget(sheet_);
    bar->addWidget(saveButton);
    for (const auto &label : {tr("PDF…"), tr("SVG…"), tr("PNG…"), tr("Outline…")}) {
        auto *button = new QPushButton(label, this);
        connect(button, &QPushButton::clicked, this, &XMindViewer::exportDialog);
        bar->addWidget(button);
    }
    bar->addStretch();
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(bar);
    layout->addWidget(view_);
    view_->installEventFilter(this);
    view_->setToolTip(tr("Double-click to edit; Tab child; Enter sibling; Delete topic; Space collapse. Drag onto a topic to reparent; wheel zoom; drag background to pan."));
    rebuild();
    auto *fit = new QPushButton(tr("Fit"), this);
    bar->addWidget(fit);
    connect(fit, &QPushButton::clicked, this, [this] { view_->fitInView(scene_->sceneRect(), Qt::KeepAspectRatio); fitted_ = true; });
}
XMindViewer::~XMindViewer() { shutdown(); scene_->clear(); items_.clear(); }
XMindDocument *XMindViewer::document() { return &model_; }
void XMindViewer::markDirty() { model_.markDirty(); setDirty(true); }

void XMindViewer::finishEditing() {
    if (auto *item = dynamic_cast<EditableTopicItem *>(scene_->focusItem())) item->commit();
}

void XMindViewer::rebuild() {
    if (rendering_) return;
    rendering_ = true;
    const auto selected = selectedNode();
    scene_->clear();
    items_.clear();
    QHash<XMindNode *, qreal> heights;
    std::function<qreal(const std::shared_ptr<XMindNode> &)> measure = [&](const auto &node) {
        auto *item = new EditableTopicItem(node, this);
        item->setData(0, QVariant::fromValue(static_cast<void *>(node.get())));
        scene_->addItem(item);
        items_.insert(node.get(), item);
        qreal childrenHeight = 0;
        for (const auto &child : model_.children(node)) childrenHeight += measure(child) + 30;
        if (childrenHeight) childrenHeight -= 30;
        const qreal height = std::max(item->boundingRect().height(), childrenHeight);
        heights.insert(node.get(), height);
        return height;
    };
    measure(model_.root());
    std::function<void(const std::shared_ptr<XMindNode> &, int, qreal)> place = [&](const auto &node, int depth, qreal top) {
        auto *item = items_.value(node.get());
        const qreal center = top + heights.value(node.get()) / 2;
        item->setPos(depth * 310, center - item->boundingRect().center().y());
        qreal next = top;
        for (const auto &child : model_.children(node)) {
            place(child, depth + 1, next);
            auto *childItem = items_.value(child.get());
            const QRectF a = item->sceneBoundingRect(), b = childItem->sceneBoundingRect();
            const QPointF start(a.right(), a.center().y()), end(b.left(), b.center().y());
            const qreal middle = (start.x() + end.x()) / 2;
            QPainterPath edge(start);
            edge.cubicTo(QPointF(middle, start.y()), QPointF(middle, end.y()), end);
            auto *line = scene_->addPath(edge, QPen(QColor("#8697ad"), 1.5));
            line->setZValue(-1);
            next += heights.value(child.get()) + 30;
        }
    };
    place(model_.root(), 0, 0);
    scene_->setSceneRect(scene_->itemsBoundingRect().adjusted(-24, -24, 24, 24));
    if (!fitted_ && isVisible() && view_->viewport()->width()>100 && view_->viewport()->height()>100) {
        view_->fitInView(scene_->sceneRect(), Qt::KeepAspectRatio);
        if (view_->transform().m11() > 1) view_->resetTransform();
        fitted_ = true;
    }
    if (selected) selectNode(selected);
    rendering_ = false;
}

void XMindViewer::showEvent(QShowEvent *event) {
    DocumentViewer::showEvent(event);
    if (!fitted_) QTimer::singleShot(0, this, [this] {
        if (fitted_ || !isVisible()) return;
        view_->fitInView(scene_->sceneRect(), Qt::KeepAspectRatio);
        if (view_->transform().m11() > 1) view_->resetTransform();
        fitted_ = true;
    });
}

std::shared_ptr<XMindNode> XMindViewer::selectedNode() const {
    XMindNode *selected = nullptr;
    for (auto *item : scene_->selectedItems()) {
        selected = static_cast<XMindNode *>(item->data(0).value<void *>());
        if (selected) break;
    }
    std::function<std::shared_ptr<XMindNode>(const std::shared_ptr<XMindNode> &)> find = [&](const auto &node) -> std::shared_ptr<XMindNode> {
        if (node.get() == selected) return node;
        for (const auto &child : node->children) if (auto match = find(child)) return match;
        return {};
    };
    return selected ? find(model_.root()) : model_.root();
}

void XMindViewer::selectNode(const std::shared_ptr<XMindNode> &node, bool edit) {
    auto *item = node ? items_.value(node.get(), nullptr) : nullptr;
    if (!item) return;
    scene_->clearSelection();
    item->setSelected(true);
    if (edit) static_cast<EditableTopicItem *>(item)->edit();
    else view_->setFocus();
}

void XMindViewer::addChild() {
    finishEditing();
    const auto node = model_.addChild(selectedNode());
    if (!node) return;
    rebuild();
    selectNode(node, true);
    setDirty(true);
}
void XMindViewer::addSibling() {
    finishEditing();
    const auto node = model_.addSibling(selectedNode());
    if (!node) return;
    rebuild();
    selectNode(node, true);
    setDirty(true);
}
void XMindViewer::deleteSelected() {
    finishEditing();
    const auto node = selectedNode();
    const auto parent = node ? node->parent.lock() : nullptr;
    if (model_.remove(node)) { rebuild(); selectNode(parent); setDirty(true); }
}

void XMindViewer::reparent(const std::shared_ptr<XMindNode> &node, const QPointF &position) {
    std::shared_ptr<XMindNode> target;
    std::function<void(const std::shared_ptr<XMindNode> &)> find = [&](const auto &current) {
        if (current != node && items_.contains(current.get()) && items_.value(current.get())->sceneBoundingRect().contains(position)) target = current;
        for (const auto &child : current->children) find(child);
    };
    find(model_.root());
    bool cycle = false;
    for (auto ancestor = target; ancestor; ancestor = ancestor->parent.lock()) if (ancestor == node) { cycle = true; break; }
    const auto previous = node->parent.lock();
    if (target && previous && target != previous && !cycle) {
        previous->children.removeOne(node);
        target->children.append(node);
        node->parent = target;
        target->collapsed = false;
        markDirty();
    } else if (target && cycle) emit statusMessage(tr("Cannot move a topic into its own descendants."));
    rebuild();
    selectNode(node);
}

bool XMindViewer::eventFilter(QObject *object, QEvent *event) {
    if (object == view_ && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        auto *text = dynamic_cast<QGraphicsTextItem *>(scene_->focusItem());
        if (text && (text->textInteractionFlags() & Qt::TextEditable)) return false;
        if (key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) return false;
        if (key->key() == Qt::Key_Tab) { addChild(); return true; }
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) { addSibling(); return true; }
        if (key->key() == Qt::Key_Delete || key->key() == Qt::Key_Backspace) { deleteSelected(); return true; }
        if (key->key() == Qt::Key_F2) { selectNode(selectedNode(), true); return true; }
        if (key->key() == Qt::Key_Space) {
            const auto node = selectedNode();
            node->collapsed = !node->collapsed;
            markDirty();
            rebuild();
            return true;
        }
    }
    return DocumentViewer::eventFilter(object, event);
}

void XMindViewer::sheetChanged(int index) {
    if (index < 0) return;
    finishEditing();
    model_.selectSheet(index);
    fitted_ = false;
    rebuild();
}
bool XMindViewer::save() {
    finishEditing();
    QString error;
    if (!model_.save(&error)) { emit statusMessage(error); return false; }
    setDirty(false);
    return true;
}

bool XMindViewer::renderExport(const QString &path, const QString &format, QString *error) {
    QRectF source = scene_->itemsBoundingRect().adjusted(-24, -24, 24, 24);
    if (!source.isValid() || !std::isfinite(source.width()) || !std::isfinite(source.height())) return fail(error, tr("Invalid mind-map export dimensions."));
    constexpr qreal maximumSide = 16384;
    constexpr qreal maximumPixels = 32 * 1024 * 1024;
    const qreal scale = std::min({2.0, maximumSide / source.width(), maximumSide / source.height(), std::sqrt(maximumPixels / source.width() / source.height())});
    const QSize size(std::max(1, static_cast<int>(std::floor(source.width() * scale))), std::max(1, static_cast<int>(std::floor(source.height() * scale))));
    QSaveFile output(path);
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly)) return fail(error, output.errorString());
    if (format == "png") {
        QImage image(size, QImage::Format_ARGB32_Premultiplied);
        if (image.isNull()) return fail(error, tr("Cannot allocate the bounded PNG export image."));
        image.fill(Qt::white);
        QPainter painter(&image);
        if (!painter.isActive()) return fail(error, tr("Cannot create PNG painter."));
        painter.setRenderHint(QPainter::Antialiasing);
        scene_->render(&painter, QRectF(QPointF(), QSizeF(size)), source);
        if (!painter.end()) return fail(error, tr("Could not finish PNG rendering."));
        QImageWriter writer(&output, "png");
        if (!writer.write(image)) return fail(error, writer.errorString());
    } else if (format == "svg") {
        QSvgGenerator generator;
        generator.setOutputDevice(&output);
        generator.setViewBox(QRectF(QPointF(), QSizeF(size)));
        generator.setSize(size);
        generator.setTitle(model_.sheetTitle(model_.selectedSheet()));
        QPainter painter;
        if (!painter.begin(&generator)) return fail(error, tr("Cannot create SVG painter."));
        scene_->render(&painter, QRectF(QPointF(), QSizeF(size)), source);
        if (!painter.end()) return fail(error, tr("Could not finish SVG rendering."));
    } else {
        QPdfWriter writer(&output);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageOrientation(source.width() > source.height() ? QPageLayout::Landscape : QPageLayout::Portrait);
        writer.setResolution(144);
        writer.setTitle(model_.sheetTitle(model_.selectedSheet()));
        QPainter painter;
        if (!painter.begin(&writer)) return fail(error, tr("Cannot create PDF painter."));
        painter.setRenderHint(QPainter::Antialiasing);
        scene_->render(&painter, QRectF(writer.pageLayout().paintRectPixels(writer.resolution())), source);
        if (!painter.end()) return fail(error, tr("Could not finish PDF rendering."));
    }
    if (output.error() != QFileDevice::NoError) return fail(error, output.errorString());
    if (output.pos() <= 0) return fail(error, tr("Export produced no data."));
    if (!output.commit()) return fail(error, output.errorString());
    return true;
}

bool XMindViewer::exportTo(const QString &destination) {
    finishEditing();
    const QFileInfo target(destination), original(path());
    if (target.absoluteFilePath() == original.absoluteFilePath()
        || (!target.canonicalFilePath().isEmpty() && target.canonicalFilePath() == original.canonicalFilePath())
        || target.absoluteFilePath() == original.absoluteFilePath() + QStringLiteral(".bak")) {
        emit statusMessage(tr("Export cannot replace the original XMind document or its backup."));
        return false;
    }
    QString error;
    const QString format = target.suffix().toLower();
    bool result = false;
    if (format == "md" || format == "txt") result = atomicWrite(destination, model_.outline().toUtf8(), &error);
    else if (format == "svg" || format == "pdf" || format == "png") {
        rebuild();
        const auto selection = selectedNode();
        scene_->clearSelection();
        result = renderExport(destination, format, &error);
        selectNode(selection);
    } else error = tr("Unsupported XMind export format: %1").arg(format);
    if (!result) emit statusMessage(error);
    return result;
}

void XMindViewer::exportDialog() {
    const auto *button = qobject_cast<QPushButton *>(sender());
    if (!button) return;
    const QString suffix = button->text().contains("PDF") ? "pdf" : button->text().contains("SVG") ? "svg" : button->text().contains("PNG") ? "png" : "md";
    const QString filter = suffix.toUpper() + QStringLiteral(" (*.%1)").arg(suffix);
    const QFileInfo source(path());
    const QString base = source.completeBaseName() + QStringLiteral("-sheet-%1").arg(model_.selectedSheet() + 1);
    QString name = QFileDialog::getSaveFileName(this, tr("Export current XMind sheet"), source.absolutePath() + '/' + base + '.' + suffix, filter);
    if (name.isEmpty()) return;
    if (QFileInfo(name).suffix().isEmpty()) name += '.' + suffix;
    if (!exportTo(name)) QMessageBox::critical(this, tr("Export failed"), tr("Could not export %1. See the status message for details.").arg(name));
}

void XMindViewer::shutdown() { finishEditing(); }
