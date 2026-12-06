#pragma once
#include <QByteArray>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QString>
#include <QWidget>

class QCloseEvent;

class StateStore final {
public:
    explicit StateStore(const QString &file = {});
    ~StateStore();
    QVariant get(const QString &key, const QVariant &fallback = {}) const;
    void set(const QString &key, const QVariant &value);
    QString fileName() const;
private:
    QString connection_;
    QSqlDatabase db_;
};

class DocumentViewer : public QWidget {
    Q_OBJECT
public:
    explicit DocumentViewer(QString path, StateStore *state, QWidget *parent = nullptr);
    ~DocumentViewer() override = default;
    QString path() const;
    virtual bool isDirty() const;
    virtual bool save();
    virtual void shutdown();
    virtual bool exportTo(const QString &path);
signals:
    void statusMessage(const QString &message);
    void dirtyChanged(bool dirty);
protected:
    void setDirty(bool dirty);
    StateStore *state() const;
private:
    QString path_;
    StateStore *state_;
    bool dirty_ = false;
};

bool atomicWrite(const QString &path, const QByteArray &contents, QString *error = nullptr);
QString nativeError(const QString &operation, const QString &details);
