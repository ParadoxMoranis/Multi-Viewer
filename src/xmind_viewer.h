#pragma once
#include "core.h"
#include <QByteArray>
#include <QDomDocument>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariant>
#include <memory>

class QComboBox;
class QGraphicsTextItem;
class EditableTopicItem;

struct XMindNode {
    QString id;
    QString title;
    QVariantMap extras;
    QList<std::shared_ptr<XMindNode>> children;
    std::weak_ptr<XMindNode> parent;
    bool collapsed = false;
    QJsonObject wrapper;
    bool wrapped = false;
    QJsonObject originalJsonNode;
    QDomElement originalXml;
};

class XMindDocument final {
public:
    explicit XMindDocument(QString path);
    QString path() const;
    int sheetCount() const;
    QString sheetTitle(int index) const;
    void selectSheet(int index);
    int selectedSheet() const;
    std::shared_ptr<XMindNode> root() const;
    QList<std::shared_ptr<XMindNode>> children(const std::shared_ptr<XMindNode> &node) const;
    std::shared_ptr<XMindNode> addChild(const std::shared_ptr<XMindNode> &parent, const QString &title = QStringLiteral("New topic"));
    std::shared_ptr<XMindNode> addSibling(const std::shared_ptr<XMindNode> &node, const QString &title = QStringLiteral("New topic"));
    bool remove(const std::shared_ptr<XMindNode> &node);
    bool dirty() const;
    void markDirty();
    QString outline() const;
    bool save(QString *error = nullptr);
    QByteArray serialize(QString *error = nullptr) const;
private:
    struct Sheet {
        QString title;
        std::shared_ptr<XMindNode> root;
        QJsonObject original;
        QDomElement originalXml;
    };
    bool readArchive(QString *error);
    std::shared_ptr<XMindNode> parseJsonNode(const QJsonObject &object, const std::shared_ptr<XMindNode> &parent);
    QJsonObject writeJsonNode(const std::shared_ptr<XMindNode> &node, const QJsonObject &old) const;
    bool loadXml(const QByteArray &xml, QString *error);
    QByteArray writeXml() const;
    QByteArray content() const;
    QList<Sheet> sheets_;
    QJsonDocument originalJson_;
    QDomDocument originalXml_;
    QByteArray contentName_;
    QByteArray archiveBytes_;
    QString path_;
    QByteArray identity_;
    int sheet_ = 0;
    bool json_ = true;
    bool dirty_ = false;
};

class XMindViewer final : public DocumentViewer {
    Q_OBJECT
public:
    XMindViewer(QString path, StateStore *state, QWidget *parent = nullptr);
    ~XMindViewer() override;
    bool save() override;
    bool exportTo(const QString &path) override;
    void shutdown() override;
    XMindDocument *document();
    void markDirty();
protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
private slots:
    void rebuild();
    void addChild();
    void addSibling();
    void deleteSelected();
    void sheetChanged(int index);
    void exportDialog();
private:
    friend class EditableTopicItem;
    std::shared_ptr<XMindNode> selectedNode() const;
    void finishEditing();
    void reparent(const std::shared_ptr<XMindNode> &node, const QPointF &position);
    void selectNode(const std::shared_ptr<XMindNode> &node, bool edit = false);
    bool renderExport(const QString &path, const QString &format, QString *error);
    XMindDocument model_;
    QGraphicsScene *scene_;
    QGraphicsView *view_;
    QComboBox *sheet_;
    QHash<XMindNode *, QGraphicsTextItem *> items_;
    bool rendering_ = false;
    bool fitted_ = false;
};
