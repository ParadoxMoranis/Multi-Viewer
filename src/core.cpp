#include "core.h"
#include <QDir>
#include <QFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QSaveFile>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>
#include <QVariant>
#include <stdexcept>

StateStore::StateStore(const QString &file) {
    const QString overrideFile=qEnvironmentVariable("WORKBENCH_STATE_FILE");
    const QString actual = !file.isEmpty() ? file : !overrideFile.isEmpty() ? overrideFile : QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + QStringLiteral("/state.sqlite3");
    QDir().mkpath(QFileInfo(actual).absolutePath());
    connection_ = QStringLiteral("study-") + QUuid::createUuid().toString(QUuid::Id128);
    db_ = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_);
    db_.setDatabaseName(actual);
    if (!db_.open()) throw std::runtime_error(db_.lastError().text().toStdString());
    QSqlQuery query(db_);
    if (!query.exec(QStringLiteral("PRAGMA journal_mode=WAL")) ||
        !query.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS state (key TEXT PRIMARY KEY, value TEXT NOT NULL)")))
        throw std::runtime_error(query.lastError().text().toStdString());
}
StateStore::~StateStore() {
    db_.close();
    db_ = {};
    QSqlDatabase::removeDatabase(connection_);
}
QVariant StateStore::get(const QString &key, const QVariant &fallback) const {
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("SELECT value FROM state WHERE key=?"));
    query.addBindValue(key);
    if (!query.exec() || !query.next()) return fallback;
    const QJsonDocument value = QJsonDocument::fromJson(query.value(0).toByteArray());
    if (!value.isObject() || !value.object().contains(QStringLiteral("value"))) return fallback;
    return value.object().value(QStringLiteral("value")).toVariant();
}
void StateStore::set(const QString &key, const QVariant &value) {
    const QJsonDocument doc(QJsonObject{{QStringLiteral("value"), QJsonValue::fromVariant(value)}});
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("INSERT INTO state(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value"));
    query.addBindValue(key); query.addBindValue(doc.toJson(QJsonDocument::Compact));
    if (!query.exec()) throw std::runtime_error(query.lastError().text().toStdString());
}
QString StateStore::fileName() const { return db_.databaseName(); }

DocumentViewer::DocumentViewer(QString path, StateStore *state, QWidget *parent)
    : QWidget(parent), path_(QFileInfo(std::move(path)).absoluteFilePath()), state_(state) {}
QString DocumentViewer::path() const { return path_; }
bool DocumentViewer::isDirty() const { return dirty_; }
bool DocumentViewer::save() { return !dirty_; }
void DocumentViewer::shutdown() {}
bool DocumentViewer::exportTo(const QString &) { return false; }
void DocumentViewer::setDirty(bool dirty) { if (dirty_ != dirty) { dirty_ = dirty; emit dirtyChanged(dirty); } }
StateStore *DocumentViewer::state() const { return state_; }
bool atomicWrite(const QString &path, const QByteArray &contents, QString *error) {
    QSaveFile output(path);
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly)) { if (error) *error = output.errorString(); return false; }
    if (output.write(contents) != contents.size()) { if (error) *error = output.errorString(); output.cancelWriting(); return false; }
    if (!output.commit()) { if (error) *error = output.errorString(); return false; }
    return true;
}
QString nativeError(const QString &operation, const QString &details) { return operation + QStringLiteral(": ") + details; }
