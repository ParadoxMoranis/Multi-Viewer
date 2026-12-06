#include "workspace_index.h"
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QSet>
#include <algorithm>
#include <functional>

bool isViewableFile(const QString &path) {
    static const QSet<QString> extensions{"pdf","md","markdown","xmind","mp4","mkv","flv","mov","webm","avi","m4v","ts","mts","m2ts","wmv","mpg","mpeg","3gp","ogv"};
    return extensions.contains(QFileInfo(path).suffix().toLower());
}

WorkspaceIndex indexWorkspace(const QString &root, const std::shared_ptr<std::atomic_bool> &cancel) {
    WorkspaceIndex result;
    const auto stopped = [&] { return cancel && cancel->load(std::memory_order_relaxed); };
    std::function<void(const QString &,int)> visit = [&](const QString &directory,int depth) {
        if(stopped())return;
        result.directories.append(directory);
        const int record=result.entries.size();
        result.entries.append({directory,true,0,{}});
        QVector<QFileInfo> directories,files;
        int count=0;
        bool deeper=false;
        QDirIterator iterator(directory,QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Readable|QDir::NoSymLinks);
        while(iterator.hasNext() && !stopped()) {
            iterator.next();
            const auto info=iterator.fileInfo();
            if(info.isDir()) {
                if(depth<5)directories.append(info);
                else deeper=true;
            } else if(info.isFile() && isViewableFile(info.fileName())) {
                ++count;
                if(count<=200)files.append(info);
                else break;
            }
        }
        if(stopped())return;
        if(count>200) {
            const QString message=QStringLiteral("%1：直属可播放/展示文件超过 200 个；该目录暂停载入，请选择较小目录或整理文件。").arg(QDir(root).relativeFilePath(directory));
            result.entries[record].notice=message;
            result.notices.append(message);
            return;
        }
        result.entries[record].viewableFiles=count;
        result.viewableFiles+=count;
        const auto byName=[](const QFileInfo &a,const QFileInfo &b){return a.fileName().compare(b.fileName(),Qt::CaseInsensitive)<0;};
        std::sort(files.begin(),files.end(),byName);
        std::sort(directories.begin(),directories.end(),byName);
        for(const auto &file:files)result.entries.append({file.absoluteFilePath(),false,0,{}});
        if(deeper) {
            const QString message=QStringLiteral("%1：已达到 5 层深度，更深目录未扫描；可单独打开该目录。").arg(QDir(root).relativeFilePath(directory));
            result.entries[record].notice=message;
            result.notices.append(message);
        }
        for(const auto &child:directories)visit(child.absoluteFilePath(),depth+1);
    };
    const QString directory=QFileInfo(root).canonicalFilePath();
    if(!directory.isEmpty() && QFileInfo(directory).isDir())visit(directory,0);
    return result;
}
