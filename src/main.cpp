#include "main_window.h"
#include "runtime_environment.h"
#include <QSurfaceFormat>
#include <QFileInfo>
#include <QApplication>
#include <QCommandLineParser>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QMutex>
#include <QStandardPaths>
#include <QTimer>
#include "core.h"
#include <QTabWidget>
#include <QTemporaryDir>
#include <QScreen>
#include <QPushButton>
#include "video_viewer.h"
#include <cstdio>

namespace {
QString logPath;
QMutex logMutex;
void writeLog(QtMsgType type, const QMessageLogContext &, const QString &message) {
    const QMutexLocker lock(&logMutex);
    const QByteArray line = (QDateTime::currentDateTime().toString(Qt::ISODateWithMs) + " [" + QString::number(type) + "] " + message + '\n').toUtf8();
    std::fwrite(line.constData(), 1, line.size(), stderr);
    QFile log(logPath);
    if (log.open(QIODevice::Append)) log.write(line);
    if (type == QtFatalMsg) std::abort();
}
}

int main(int argc, char **argv) {
#if defined(Q_OS_LINUX)
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && !qEnvironmentVariableIsEmpty("DISPLAY")) qputenv("QT_QPA_PLATFORM", "xcb");
#endif
#if defined(Q_OS_MACOS)
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3,2);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QSurfaceFormat::setDefaultFormat(format);
#endif
    QApplication app(argc, argv);
    QApplication::setApplicationName("NativeStudyWorkbench");
    QApplication::setOrganizationName("Local Study Tools");
    configureRuntimeEnvironment();
    const QString logDirectory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(logDirectory);
    logPath = logDirectory + "/workbench.log";
    qInstallMessageHandler(writeLog);
    QCommandLineParser parser;
    parser.setApplicationDescription("Pure-native, local-first study workspace");
    parser.addHelpOption();
    parser.addPositionalArgument("path", "Existing folder or document");
    QCommandLineOption smoke("smoke", "Open all sample formats, split panes, export and exit normally", "fixture-directory");
    QCommandLineOption screenshot("screenshot", "Save a native window capture during smoke", "png-path");
    parser.addOption(smoke);
    parser.addOption(screenshot);
    QCommandLineOption videoPreview("video-preview","Show video controls and directory drawer in smoke screenshot");
    parser.addOption(videoPreview);
    if (!parser.parse(app.arguments())) {
        const QByteArray error = parser.errorText().toUtf8();
        std::fprintf(stderr, "%s\n", error.constData());
        return 1;
    }
    if (parser.isSet(QStringLiteral("help")) || parser.isSet(QStringLiteral("help-all"))) {
        const QByteArray help = parser.helpText().toUtf8();
        std::fwrite(help.constData(), 1, help.size(), stdout);
        return 0;
    }
    QTemporaryDir smokeState;
    if(parser.isSet(smoke))qputenv("WORKBENCH_STATE_FILE",QFile::encodeName(smokeState.filePath("state.sqlite3")));
    try {
        MainWindow window;
        if (parser.isSet(smoke)) {
            const QString fixtures = QFileInfo(parser.value(smoke)).absoluteFilePath();
            window.openWorkspace(fixtures);
            window.openDocument(fixtures + "/sample.pdf", 0);
            window.openDocument(fixtures + "/sample.mp4", 0);
            window.splitWorkspace();
            window.openDocument(fixtures + "/sample.md", 1);
            window.openDocument(fixtures + "/sample.xmind", 1);
            if (QApplication::platformName() != "offscreen") {
                for (auto *player : window.findChildren<VideoViewer *>()) player->setPaused(true);
                QTimer::singleShot(2000, &window, [&window] { for (auto *player : window.findChildren<VideoViewer *>()) if(player->duration()>0)player->seek(1.0); });
            }
            window.show();
            if (QApplication::platformName() != "offscreen") { window.raise(); window.activateWindow(); }
            QTimer::singleShot(2500,&window,[&window,&parser,&videoPreview] {
                for(auto *pane:window.findChildren<QTabWidget *>())for(int i=0;i<pane->count();++i){
                    auto *document=qobject_cast<DocumentViewer *>(pane->widget(i));if(!document)continue;
                    const QString extension=QFileInfo(document->path()).suffix();
                    if((parser.isSet(videoPreview) && extension=="mp4") || (!parser.isSet(videoPreview) && extension=="pdf") || extension=="md")pane->setCurrentIndex(i);
                }
                if(parser.isSet(videoPreview)) {
                    window.setDirectoryDrawerVisible(true);
                    if(auto *pin=window.findChild<QPushButton *>("directoryPin"))pin->setChecked(true);
                }
            });
            QTimer::singleShot(4000, &window, [&] {
                bool valid = window.paneCount() == 2 && window.tabCount(0) == 2 && window.tabCount(1) == 2;
                if(qEnvironmentVariableIsSet("WORKBENCH_VERIFY_NATIVE_VIDEO")){
                    for(auto *player:window.findChildren<VideoViewer *>()){
                        if(player->decodedWidth()<=0 || !player->lastError().isEmpty())valid=false;
#if defined(Q_OS_MACOS)
                        if(player->presentedFrames()<=0)valid=false;
#endif
                    }
                }
#if defined(Q_OS_LINUX)
                QFile maps("/proc/self/maps");
                if (maps.open(QIODevice::ReadOnly)) {
                    const QByteArray loaded=maps.readAll();
                    for(const QByteArray &engine : {QByteArray("libQt6WebEngine"),QByteArray("libQt6WebView"),QByteArray("libwebkit"),QByteArray("libcef")})
                        if(loaded.contains(engine)){qCritical("Forbidden browser engine loaded: %s",engine.constData());valid=false;}
                } else valid=false;
#endif
                if (parser.isSet(screenshot)) {
                    const QPixmap capture=window.grab();
                    valid = capture.save(parser.value(screenshot)) && valid;
                }
                QTemporaryDir exports;
                for (auto *pane : window.findChildren<QTabWidget *>()) for (int i = 0; i < pane->count(); ++i) {
                    auto *viewer = qobject_cast<DocumentViewer *>(pane->widget(i));
                    if (!viewer) continue;
                    const QString suffix = QFileInfo(viewer->path()).suffix();
                    if (suffix == "md") valid = viewer->exportTo(exports.filePath("notes.pdf")) && viewer->exportTo(exports.filePath("notes.html")) && valid;
                    if (suffix == "xmind") for (const QString &format : {"pdf", "svg", "png", "md"}) valid = viewer->exportTo(exports.filePath("map." + format)) && valid;
                }
                if (!valid) { app.exit(2); return; }
                window.close();
            });
        } else {
            const QStringList arguments = parser.positionalArguments();
            if (!arguments.isEmpty()) {
                const QFileInfo target(arguments.front());
                if (target.isDir()) window.openWorkspace(target.absoluteFilePath());
                else window.openDocument(target.absoluteFilePath());
            }
            window.show();
        }
        return app.exec();
    } catch (const std::exception &error) {
        qCritical("%s", error.what());
        if (QApplication::platformName() != "offscreen") QMessageBox::critical(nullptr, app.applicationName(), QString::fromUtf8(error.what()));
        return 1;
    }
}
