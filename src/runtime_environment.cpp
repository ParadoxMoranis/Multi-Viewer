#include "runtime_environment.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QProcessEnvironment>
#include <clocale>

void configureRuntimeEnvironment(){
    std::setlocale(LC_NUMERIC,"C");
    QStringList paths=qEnvironmentVariable("PATH").split(QDir::listSeparator(),Qt::SkipEmptyParts);
    QStringList candidates;
#if defined(Q_OS_MACOS)
    candidates={"/opt/homebrew/bin","/usr/local/bin","/Library/TeX/texbin","/opt/homebrew/opt/texlive/bin","/usr/local/opt/texlive/bin"};
#elif defined(Q_OS_WIN)
    const QString local=qEnvironmentVariable("LOCALAPPDATA");
    const QString programFiles=qEnvironmentVariable("ProgramFiles");
    const QString msys=qEnvironmentVariable("WORKBENCH_MSYS2_ROOT","C:/msys64");
    candidates={QCoreApplication::applicationDirPath(),msys+"/ucrt64/bin",programFiles+"/Pandoc",local+"/Pandoc",local+"/NativeStudyWorkbench/tools/pandoc/3.14/pandoc-3.14"};
#endif
    for(const QString &candidate:candidates)if(QFileInfo(candidate).isDir()&&!paths.contains(candidate))paths.append(candidate);
    qputenv("PATH",paths.join(QDir::listSeparator()).toUtf8());
    QStringList fontDirectories;
#if defined(Q_OS_WIN)
    fontDirectories={qEnvironmentVariable("LOCALAPPDATA")+"/Microsoft/Windows/Fonts",qEnvironmentVariable("LOCALAPPDATA")+"/NativeStudyWorkbench/fonts","C:/msys64/ucrt64/share/fonts"};
#elif defined(Q_OS_MACOS)
    fontDirectories={QDir::homePath()+"/Library/Fonts","/Library/Fonts"};
#endif
    for(const QString &directory:fontDirectories){
        const auto fonts=QDir(directory).entryInfoList({"*.ttf","*.otf","*.ttc"},QDir::Files);
        for(const auto &font:fonts)if(font.fileName().contains("Noto",Qt::CaseInsensitive))QFontDatabase::addApplicationFont(font.absoluteFilePath());
    }
}
