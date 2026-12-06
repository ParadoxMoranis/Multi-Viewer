#pragma once
#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <memory>

struct WorkspaceEntry {
    QString path;
    bool directory = false;
    int viewableFiles = 0;
    QString notice;
};
struct WorkspaceIndex {
    QVector<WorkspaceEntry> entries;
    QStringList directories;
    QStringList notices;
    int viewableFiles = 0;
};
// Root depth is zero. Every directory admits at most 200 directly contained supported files.
bool isViewableFile(const QString &path);
WorkspaceIndex indexWorkspace(const QString &root, const std::shared_ptr<std::atomic_bool> &cancel = {});
