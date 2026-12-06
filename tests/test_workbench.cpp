#include "main_window.h"
#include "core.h"
#include "pdf_viewer.h"
#include "markdown_viewer.h"
#include "xmind_viewer.h"
#include "video_viewer.h"
#include "runtime_environment.h"
#include "workspace_index.h"
#include <QDir>
#include <QCursor>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QImage>
#include <QLineEdit>
#include <QPdfDocument>
#include <QPdfBookmarkModel>
#include <QPdfSelection>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QGraphicsView>
#include <QGraphicsTextItem>
#include <QTreeWidget>
#include <QTreeView>
#include <QSortFilterProxyModel>
#include <QLabel>
#include <QSignalSpy>
#include <QMouseEvent>
#include <QTextBlock>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QTabWidget>
#include <QSlider>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTest>
#include <QXmlStreamReader>
#include <zip.h>

namespace {
QString fixture(const char *name) { return QStringLiteral(FIXTURE_DIR) + '/' + QString::fromUtf8(name); }
QByteArray bytes(const QString &path) { QFile file(path); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{}; }
QByteArray zipEntry(const QString &path, const char *name) {
    int error = 0;
    zip_t *archive = zip_open(QFile::encodeName(path).constData(), ZIP_RDONLY, &error);
    if (!archive) return {};
    zip_stat_t stat;
    zip_stat_init(&stat);
    QByteArray result;
    if (zip_stat(archive, name, 0, &stat) == 0) {
        if (auto *file = zip_fopen(archive, name, 0)) {
            result.resize(static_cast<qsizetype>(stat.size));
            if (zip_fread(file, result.data(), stat.size) != static_cast<zip_int64_t>(stat.size)) result.clear();
            zip_fclose(file);
        }
    }
    zip_close(archive);
    return result;
}
}

class WorkbenchTest final : public QObject {
    Q_OBJECT
    QTemporaryDir environment_;
private slots:
    void initTestCase() {
        QVERIFY(environment_.isValid());
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(environment_.filePath("config")));
        qputenv("XDG_CACHE_HOME", QFile::encodeName(environment_.filePath("cache")));
        QApplication::setApplicationName("WorkbenchNativeTests");
        configureRuntimeEnvironment();
    }

    void stateStoreRoundTrip() {
        QTemporaryDir temp;
        const QString file = temp.filePath("state.sqlite3");
        const QVariantMap colliding{{"v", "user value"}};
        {
            StateStore state(file);
            state.set("workspace", QStringLiteral("课程复习"));
            state.set("page", 4);
            state.set("user-map", colliding);
            state.set("paths", QStringList{"left.pdf", "right.md"});
            state.set("media", QVariantMap{{"position", 1.25}, {"volume", 71}});
        }
        StateStore reopened(file);
        QCOMPARE(reopened.get("workspace").toString(), QStringLiteral("课程复习"));
        QCOMPARE(reopened.get("page").toInt(), 4);
        QCOMPARE(reopened.get("user-map").toMap(), colliding);
        QCOMPARE(reopened.get("paths").toStringList(), (QStringList{"left.pdf", "right.md"}));
        QCOMPARE(reopened.get("media").toMap().value("position").toDouble(), 1.25);
        QCOMPARE(reopened.get("absent", "fallback").toString(), QStringLiteral("fallback"));
    }

    void atomicWriteReplaces() {
        QTemporaryDir temp;
        const QString path = temp.filePath("note.md");
        QVERIFY(atomicWrite(path, "original"));
        QVERIFY(atomicWrite(path, "中文更新"));
        QCOMPARE(bytes(path), QByteArray("中文更新"));
        QString error;
        QVERIFY(!atomicWrite(temp.path(), "bad", &error));
        QVERIFY(!error.isEmpty());
    }

    void generatedFixturesAreReal() {
        QPdfDocument pdf;
        QCOMPARE(pdf.load(fixture("sample.pdf")), QPdfDocument::Error::None);
        QCOMPARE(pdf.pageCount(), 3);
        QVERIFY(pdf.getAllText(2).text().contains("Local native PDF"));
        QPdfBookmarkModel toc;
        toc.setDocument(&pdf);
        QVERIFY(toc.rowCount() >= 3);
        QCOMPARE(QImage(fixture("study-image.png")).size(), QSize(640, 400));
        QVERIFY(zipEntry(fixture("sample.xmind"), "content.json").contains("rootTopic"));
        QVERIFY(zipEntry(fixture("legacy.xmind"), "content.xml").contains("keep-relation"));
        QProcess probe;
        probe.start("ffprobe", {"-v", "error", "-show_entries", "format=duration:stream=codec_type", "-of", "json", fixture("sample.mp4")});
        QVERIFY(probe.waitForFinished(10000));
        const QByteArray streams = probe.readAllStandardOutput();
        QVERIFY(streams.contains("video")); QVERIFY(streams.contains("audio")); QVERIFY(streams.contains("3.000000"));
    }

    void pdfLoadsAndPersistsPage() {
        QTemporaryDir temp;
        StateStore state(temp.filePath("state.sqlite3"));
        {
            PdfViewer viewer(fixture("sample.pdf"), &state);
            viewer.resize(900, 700); viewer.show();
            QCOMPARE(viewer.pageCount(), 3);
            viewer.goToPage(2);
            QCOMPARE(viewer.page(), 2);
            QTRY_VERIFY_WITH_TIMEOUT(viewer.cachedPageCount()>0,5000);
            QVERIFY(viewer.cachedBytes()>1000);
            auto *mode=viewer.findChild<QComboBox *>("pdf.mode");
            auto *zoom=viewer.findChild<QComboBox *>("pdf.zoom");
            auto *toc=viewer.findChild<QComboBox *>("pdf.bookmarks");
            auto *query=viewer.findChild<QLineEdit *>("pdf.search");
            QVERIFY(mode && zoom && toc && query);
            QVERIFY(toc->count()>=4);
            toc->setCurrentIndex(1);
            QCOMPARE(viewer.page(),0);
            mode->setCurrentIndex(1);
            zoom->setCurrentIndex(4);
            viewer.goToPage(2);
            QTRY_VERIFY_WITH_TIMEOUT(viewer.cachedPageCount()>0,5000);
            QVERIFY(viewer.cachedBytes()<=48*1024*1024);
            QVERIFY(viewer.cachedPageCount()<=3);
            query->setText("Local native PDF");
            QTest::keyClick(query,Qt::Key_Return);
            QTRY_COMPARE_WITH_TIMEOUT(viewer.page(),2,5000);
            auto *result=viewer.findChild<QLabel *>("pdf.searchResults");
            QVERIFY(result);
            QTRY_VERIFY_WITH_TIMEOUT(result->text().contains("matches"),5000);
            QVERIFY(!viewer.grab().isNull());
            viewer.shutdown();
        }
        PdfViewer restored(fixture("sample.pdf"), &state);
        QCOMPARE(restored.page(), 2);
        restored.goToPage(100);
        QCOMPARE(restored.page(), 2);
        restored.goToPage(-1);
        QCOMPARE(restored.page(), 0);
        restored.shutdown();
    }

    void markdownNativeEditorAndExport() {
        QTemporaryDir temp;
        StateStore state(temp.filePath("state.sqlite3"));
        const QString local = temp.filePath("study.md");
        QVERIFY(QFile::copy(fixture("sample.md"), local));
        QVERIFY(QFile::copy(fixture("study-image.png"), temp.filePath("study-image.png")));
        MarkdownViewer viewer(local, &state);
        QSignalSpy ready(&viewer,&MarkdownViewer::previewReady);
        QTRY_VERIFY_WITH_TIMEOUT(ready.count()>0,30000);
        auto *preview=viewer.findChild<QTextBrowser *>("markdownPreview");
        QVERIFY(preview);
        QVERIFY(preview->toPlainText().contains(QStringLiteral("考研")));
        QVERIFY(preview->toHtml().contains("<table"));
        int formulaImages=0;
        for(QTextBlock block=preview->document()->begin();block.isValid();block=block.next()) for(auto it=block.begin();!it.atEnd();++it){
            const auto fragment=it.fragment();
            if(!fragment.charFormat().isImageFormat())continue;
            const QString name=fragment.charFormat().toImageFormat().name();
            if(!name.startsWith("data:image/"))continue;
            const QImage image=qvariant_cast<QImage>(preview->document()->resource(QTextDocument::ImageResource,QUrl(name)));
            QVERIFY(!image.isNull());
            if(image.width()!=640)++formulaImages;
        }
        QVERIFY(formulaImages>=3);
        const int before=viewer.cacheHits();
        QString error;
        connect(&viewer, &DocumentViewer::statusMessage, this, [&error](const QString &value) { error = value; });
        auto *editor = viewer.findChild<QPlainTextEdit *>();
        QVERIFY(editor);
        QVERIFY(editor->toPlainText().contains(QStringLiteral("考研")));
        editor->appendPlainText("\n## 新标题\n\n实际修改，20% 和 a_b & c。\n");
        QVERIFY(viewer.isDirty());
        QVERIFY(viewer.save());
        QVERIFY(bytes(local).contains("实际修改"));
        ready.clear();
        editor->undo();
        QTRY_VERIFY_WITH_TIMEOUT(viewer.cacheHits()>before,30000);
        ready.clear();
        editor->redo();
        QTRY_VERIFY_WITH_TIMEOUT(ready.count()>0,30000);
        QVERIFY(viewer.save());
        QVERIFY2(viewer.exportTo(temp.filePath("render.html")), qPrintable(error));
        const QByteArray html = bytes(temp.filePath("render.html"));
        QVERIFY(html.contains("<table"));
        QVERIFY(html.contains("data:image/"));
        QVERIFY(!html.contains("file:///tmp/"));
        ready.clear();
        QImage altered(temp.filePath("study-image.png"));
        altered.fill(QColor("#b3d6ef"));
        QVERIFY(altered.save(temp.filePath("study-image.png")));
        QTRY_VERIFY_WITH_TIMEOUT(ready.count()>0,30000);
        QVERIFY(viewer.exportTo(temp.filePath("changed.html")));
        QVERIFY(bytes(temp.filePath("changed.html"))!=html);
        QVERIFY2(viewer.exportTo(temp.filePath("render.pdf")), qPrintable(error));
        QVERIFY(bytes(temp.filePath("render.pdf")).startsWith("%PDF-"));
        QPdfDocument pdf;
        QCOMPARE(pdf.load(temp.filePath("render.pdf")), QPdfDocument::Error::None);
        QVERIFY(pdf.pageCount() >= 1);
        QString text;
        for (int page=0; page<pdf.pageCount(); ++page) text += pdf.getAllText(page).text();
        QVERIFY(text.contains(QStringLiteral("考研")));
        QVERIFY(text.contains(QStringLiteral("新标题")));
        QProcess fonts;
        fonts.start("pdffonts", {temp.filePath("render.pdf")});
        QVERIFY(fonts.waitForFinished(10000));
        const QByteArray embedded=fonts.readAllStandardOutput();
        QVERIFY(embedded.contains("NotoSerifCJK") || embedded.contains("NotoSansCJK"));
        QVERIFY(embedded.contains("yes"));
        QProcess images;
        images.start("pdfimages", {"-list", temp.filePath("render.pdf")});
        QVERIFY(images.waitForFinished(10000));
        QVERIFY(images.readAllStandardOutput().contains("640"));
        QVERIFY2(viewer.exportTo(temp.filePath("source.md")), qPrintable(error));
        QCOMPARE(bytes(temp.filePath("source.md")), bytes(local));
        viewer.shutdown();
    }

    void markdownPaginationAndUnsafeFormula() {
        QTemporaryDir temp;
        const QString source=temp.filePath("long.md");
        QString text=QStringLiteral("# 长文档\n\n");
        for(int i=0;i<170;++i)text+=QStringLiteral("第 %1 段：原生排版保持中文可搜索，自动分页并保留数学公式 $x^2+1$。\n\n").arg(i);
        QVERIFY(atomicWrite(source,text.toUtf8()));
        StateStore state(temp.filePath("state.sqlite3"));
        MarkdownViewer viewer(source,&state);
        QString error;
        connect(&viewer,&DocumentViewer::statusMessage,this,[&error](const QString &message){error=message;});
        QVERIFY2(viewer.exportTo(temp.filePath("long.pdf")),qPrintable(error));
        QPdfDocument pdf;
        QCOMPARE(pdf.load(temp.filePath("long.pdf")),QPdfDocument::Error::None);
        QVERIFY(pdf.pageCount()>3);
        QVERIFY(pdf.getAllText(pdf.pageCount()-1).text().contains(QStringLiteral("169")));
        auto *editor=viewer.findChild<QPlainTextEdit *>("markdownSource");
        QVERIFY(editor);
        editor->setPlainText(QStringLiteral("# unsafe\n\n$\\input{/etc/passwd}$\n"));
        QVERIFY(!viewer.exportTo(temp.filePath("unsafe.pdf")));
        QVERIFY(!QFileInfo::exists(temp.filePath("unsafe.pdf")));
        QVERIFY(error.contains("unsafe",Qt::CaseInsensitive));
        viewer.shutdown();
    }

    void xmindRoundTripAndExports() {
        QTemporaryDir temp;
        const QString path = temp.filePath("map.xmind");
        QVERIFY(QFile::copy(fixture("sample.xmind"), path));
        const QByteArray original = bytes(path);
        const QByteArray metadata = zipEntry(path, "metadata.json");
        StateStore state(temp.filePath("state.sqlite3"));
        XMindViewer viewer(path, &state);
        QString saveError;connect(&viewer,&DocumentViewer::statusMessage,this,[&saveError](const QString &message){saveError=message;});
        QCOMPARE(viewer.document()->sheetCount(), 2);
        const auto child = viewer.document()->addChild(viewer.document()->root(), "新节点");
        QVERIFY(child);
        QVERIFY2(viewer.save(),qPrintable(saveError));
        QCOMPARE(bytes(path + ".bak"), original);
        QCOMPARE(zipEntry(path, "metadata.json"), metadata);
        QCOMPARE(zipEntry(path, "resources/keep.txt"), QByteArray("preserved attachment\n"));
        XMindDocument reopened(path);
        QVERIFY(reopened.outline().contains("新节点"));
        const QByteArray previous = bytes(path);
        viewer.document()->root()->title = "修改后的根主题";
        viewer.document()->markDirty();
        QVERIFY(viewer.save());
        QCOMPARE(bytes(path + ".bak"), previous);
        for (const QString &suffix : QStringList{".svg", ".png", ".pdf", ".md"}) {
            const QString output = temp.filePath("map" + suffix);
            QVERIFY(viewer.exportTo(output));
            const QByteArray exported = bytes(output);
            if (suffix == ".pdf") {
                QVERIFY(exported.startsWith("%PDF-")); QPdfDocument pdf; QCOMPARE(pdf.load(output), QPdfDocument::Error::None); QCOMPARE(pdf.pageCount(), 1);
                QProcess textExtractor; textExtractor.start("pdftotext",{output,"-"}); QVERIFY(textExtractor.waitForFinished(10000));
                const QString extracted=QString::fromUtf8(textExtractor.readAllStandardOutput());
                QVERIFY2(extracted.contains(QStringLiteral("修改后的根主题")),qPrintable(extracted));
                QProcess images; images.start("pdfimages",{"-list",output}); QVERIFY(images.waitForFinished(10000));
                QVERIFY(!QRegularExpression("\\n\\s*1\\s+\\d+\\s+image").match(QString::fromUtf8(images.readAllStandardOutput())).hasMatch());
            }
            if (suffix == ".png") { QVERIFY(exported.startsWith("\x89PNG")); const QImage image(output); QVERIFY(!image.isNull()); QVERIFY(image.width()>200 && image.height()>100); }
            if (suffix == ".svg") {
                QXmlStreamReader xml(exported); bool svg=false,vector=false;
                while(!xml.atEnd()){xml.readNext();if(xml.isStartElement() && xml.name()=="svg")svg=true;if(xml.isStartElement() && (xml.name()=="path" || xml.name()=="text"))vector=true;}
                QVERIFY(!xml.hasError()); QVERIFY(svg && vector);
            }
            if (suffix == ".md") QVERIFY(exported.contains("新节点"));
        }
        const QByteArray sibling=bytes(temp.filePath("map.svg"));
        QVERIFY(viewer.exportTo(temp.filePath("map.pdf")));
        QCOMPARE(bytes(temp.filePath("map.svg")),sibling);
        viewer.shutdown();
    }

    void xmindLegacyAndConcurrentSave() {
        QTemporaryDir temp;
        const QString path=temp.filePath("legacy.xmind");
        QVERIFY(QFile::copy(fixture("legacy.xmind"),path));
        XMindDocument doc(path);
        doc.root()->title="修改旧版主题"; doc.markDirty();
        QString initialError;QVERIFY2(doc.save(&initialError),qPrintable(initialError));
        const QByteArray content=zipEntry(path,"content.xml");
        QVERIFY(content.contains("keep-relation")); QVERIFY(content.contains("keep-style")); QVERIFY(content.contains("保留笔记"));
        QVERIFY(XMindDocument(path).outline().contains("修改旧版主题"));
        const QByteArray changed=bytes(path)+"external mutation";
        QVERIFY(atomicWrite(path,changed));
        QString error;
        QVERIFY(!doc.save(&error)); QVERIFY(!error.isEmpty()); QCOMPARE(bytes(path),changed);
    }

    void xmindNativeEditingShortcutsAndDrag() {
        QTemporaryDir temp;
        const QString path=temp.filePath("interactive.xmind");
        QVERIFY(QFile::copy(fixture("sample.xmind"),path));
        StateStore state(temp.filePath("state.sqlite3"));
        XMindViewer viewer(path,&state);
        viewer.resize(1200,700); viewer.show();
        auto *view=viewer.findChild<QGraphicsView *>();
        QVERIFY(view);
        QCoreApplication::processEvents();
        QVERIFY(view->transform().m11()>.15);
        auto *scene=view->scene();
        const auto root=viewer.document()->root();
        const auto initial=root->children.size();
        view->setFocus();
        QTest::keyClick(view,Qt::Key_Tab);
        QCOMPARE(root->children.size(),initial+1);
        const auto added=root->children.back();
        auto *editing=dynamic_cast<QGraphicsTextItem *>(scene->focusItem());
        QVERIFY(editing);
        editing->setPlainText(QStringLiteral("原生编辑节点"));
        QTest::keyClick(view,Qt::Key_Return);
        QCoreApplication::processEvents();
        QCOMPARE(added->title,QStringLiteral("原生编辑节点"));
        QVERIFY(viewer.isDirty());
        auto itemFor=[scene](XMindNode *node)->QGraphicsTextItem *{for(auto *item:scene->items())if(item->data(0).value<void*>()==node)return dynamic_cast<QGraphicsTextItem *>(item);return nullptr;};
        scene->clearSelection(); itemFor(root.get())->setSelected(true);
        QTest::keyClick(view,Qt::Key_Space);
        QVERIFY(root->collapsed);
        QVERIFY(itemFor(added.get())==nullptr);
        QTest::keyClick(view,Qt::Key_Space);
        QVERIFY(!root->collapsed);
        const auto moved=root->children.front()->children.front();
        const auto target=root->children.at(1);
        auto *moving=itemFor(moved.get());
        auto *destination=itemFor(target.get());
        QVERIFY(moving && destination);
        const QPoint start=view->mapFromScene(moving->sceneBoundingRect().center());
        const QPoint end=view->mapFromScene(destination->sceneBoundingRect().center());
        QTest::mousePress(view->viewport(),Qt::LeftButton,Qt::NoModifier,start);
        QMouseEvent movement(QEvent::MouseMove,QPointF(end),QPointF(view->viewport()->mapToGlobal(end)),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(view->viewport(),&movement);
        QTest::mouseRelease(view->viewport(),Qt::LeftButton,Qt::NoModifier,end);
        QTRY_VERIFY_WITH_TIMEOUT(moved->parent.lock()==target,3000);
        scene->clearSelection(); itemFor(added.get())->setSelected(true); view->setFocus();
        QTest::keyClick(view,Qt::Key_Delete);
        QCOMPARE(root->children.size(),initial);
        QVERIFY(viewer.save());
        XMindDocument reopened(path);
        QVERIFY(!reopened.outline().contains(QStringLiteral("原生编辑节点")));
        viewer.shutdown();
    }

    void videoLibmpvDecodesAndPersists() {
        QTemporaryDir temp;
        StateStore state(temp.filePath("state.sqlite3"));
        const QString key="video:"+QFileInfo(fixture("sample.mp4")).absoluteFilePath();
        state.set(key,QVariantMap{{"position",.5},{"volume",37.},{"speed",1.25}});
        {
            VideoViewer viewer(fixture("sample.mp4"),&state);
            viewer.setPaused(true);
            QTRY_VERIFY_WITH_TIMEOUT(viewer.duration()>2.9,10000);
            QTRY_COMPARE_WITH_TIMEOUT(viewer.decodedWidth(),320,10000);
            QTRY_VERIFY_WITH_TIMEOUT(viewer.position()>=.4,5000);
            QVERIFY(viewer.pitchCorrection());
            QCOMPARE(viewer.volume(),37.);
            viewer.setPlaybackSpeed(1.5);
            viewer.setVolume(62.);
            viewer.setPaused(false);
            QTRY_VERIFY_WITH_TIMEOUT(viewer.position()>.65,5000);
            viewer.setPaused(true);
            QVERIFY(viewer.save());
            QVERIFY2(viewer.lastError().isEmpty(),qPrintable(viewer.lastError()));
            viewer.shutdown();
        }
        const QVariantMap saved=state.get(key).toMap();
        QVERIFY(saved.value("position").toDouble()>.6);
        QCOMPARE(saved.value("volume").toDouble(),62.);
        QCOMPARE(saved.value("speed").toDouble(),1.5);
        VideoViewer restored(fixture("sample.mp4"),&state);
        restored.setPaused(true);
        QTRY_VERIFY_WITH_TIMEOUT(restored.duration()>2.9,10000);
        QTRY_VERIFY_WITH_TIMEOUT(restored.position()>.6,5000);
        QCOMPARE(restored.playbackSpeed(),1.5);
        QCOMPARE(restored.volume(),62.);
        restored.shutdown();
    }

    void unicodeNativeFilePaths(){
        QTemporaryDir temp;
        const QString directory=temp.filePath(QStringLiteral("中文资料 空格"));QVERIFY(QDir().mkpath(directory));
        const QString map=directory+QStringLiteral("/思维图.xmind");QVERIFY(QFile::copy(fixture("sample.xmind"),map));
        XMindDocument doc(map);doc.root()->title=QStringLiteral("跨平台文字");doc.markDirty();QString error;QVERIFY2(doc.save(&error),qPrintable(error));QVERIFY(XMindDocument(map).outline().contains(QStringLiteral("跨平台文字")));
        const QString media=directory+QStringLiteral("/网课视频.mp4");QVERIFY(QFile::copy(fixture("sample.mp4"),media));
        StateStore state(temp.filePath("state.sqlite3"));VideoViewer viewer(media,&state);viewer.setPaused(true);QTRY_COMPARE_WITH_TIMEOUT(viewer.decodedWidth(),320,10000);QVERIFY2(viewer.lastError().isEmpty(),qPrintable(viewer.lastError()));viewer.shutdown();
    }

    void advancedVideoControlsAndContainers() {
        QTemporaryDir temp;
        StateStore state(temp.filePath("state.sqlite3"));
        const QString file=fixture("sample.mp4");
        {
            VideoViewer player(file,&state);player.resize(960,650);player.show();player.setPaused(true);
            QTRY_COMPARE_WITH_TIMEOUT(player.decodedWidth(),320,10000);QTRY_VERIFY_WITH_TIMEOUT(player.duration()>2.9,10000);
            QCOMPARE(player.decodedHeight(),240);QVERIFY(!player.videoCodec().isEmpty());
            player.setBrightness(23);QCOMPARE(player.brightness(),23.);
            player.setMuted(true);QVERIFY(player.muted());player.setVolume(44);QCOMPARE(player.volume(),44.);
            player.setDecodeMode(VideoViewer::DecodeMode::AutoCopy);QCOMPARE(player.decodeMode(),VideoViewer::DecodeMode::AutoCopy);
            player.setDecodeMode(VideoViewer::DecodeMode::Software);QCOMPARE(player.decodeMode(),VideoViewer::DecodeMode::Software);
            player.setFocus();QTest::keyClick(&player,Qt::Key_B);QCOMPARE(player.brightness(),28.);
            QTest::keyClick(&player,Qt::Key_B,Qt::ShiftModifier);QCOMPARE(player.brightness(),23.);
            QTest::keyClick(&player,Qt::Key_M);QVERIFY(!player.muted());
            QTest::keyClick(&player,Qt::Key_Up);QCOMPARE(player.volume(),49.);
            QTest::keyClick(&player,Qt::Key_Period);QCOMPARE(player.playbackSpeed(),1.25);
            player.seekTo(1.5);QTRY_VERIFY_WITH_TIMEOUT(qAbs(player.position()-1.5)<.2,3000);
            QTest::keyClick(&player,Qt::Key_Home);QTRY_VERIFY_WITH_TIMEOUT(player.position()<.2,3000);
            auto *timeline=player.findChild<QSlider *>("videoTimeline");QVERIFY(timeline);
            QTest::mouseClick(timeline,Qt::LeftButton,Qt::NoModifier,QPoint(timeline->width()*2/3,timeline->height()/2));
            QTRY_VERIFY_WITH_TIMEOUT(player.position()>1.5,3000);
            QSignalSpy fullscreen(&player,&VideoViewer::fullscreenRequested);player.setFocus();QTest::keyClick(&player,Qt::Key_F);QCOMPARE(fullscreen.count(),1);
            player.setFullscreen(true);QTest::keyClick(&player,Qt::Key_Escape);QCOMPARE(fullscreen.count(),2);
            player.setMuted(true);player.setBrightness(31);QVERIFY(player.save());QVERIFY2(player.lastError().isEmpty(),qPrintable(player.lastError()));player.shutdown();
        }
        {
            VideoViewer reopened(file,&state);reopened.setPaused(true);QTRY_VERIFY_WITH_TIMEOUT(reopened.duration()>2.9,10000);
            QCOMPARE(reopened.brightness(),31.);QVERIFY(reopened.muted());QCOMPARE(reopened.volume(),49.);QCOMPARE(reopened.playbackSpeed(),1.25);
            reopened.resetPlaybackSettings();QCOMPARE(reopened.brightness(),0.);QVERIFY(!reopened.muted());QCOMPARE(reopened.volume(),80.);QCOMPARE(reopened.playbackSpeed(),1.);reopened.shutdown();
        }
        for(const QString &extension:QStringList{"mkv","flv"}){
            const QString target=temp.filePath("lesson."+extension);QProcess ffmpeg;
            QStringList args{"-hide_banner","-loglevel","error","-y","-i",file};
            if(extension=="mkv")args<<"-c"<<"copy";else args<<"-c:v"<<"flv"<<"-c:a"<<"mp3";
            args<<target;ffmpeg.start("ffmpeg",args);QVERIFY(ffmpeg.waitForFinished(20000));QCOMPARE(ffmpeg.exitCode(),0);
            VideoViewer player(target,&state);player.setPaused(true);QTRY_COMPARE_WITH_TIMEOUT(player.decodedWidth(),320,10000);QTRY_VERIFY_WITH_TIMEOUT(player.duration()>2.8,10000);QVERIFY2(player.lastError().isEmpty(),qPrintable(player.lastError()));player.shutdown();
        }
    }

    void boundedWorkspaceDepthAndFileCounts() {
        QTemporaryDir temp;
        const QString root=temp.path();
        QVERIFY(QDir().mkpath(root+"/accepted"));QVERIFY(QDir().mkpath(root+"/overflow"));
        for(int i=0;i<201;++i){
            if(i<200)QVERIFY(atomicWrite(root+QString("/accepted/%1.md").arg(i),"# note"));
            QVERIFY(atomicWrite(root+QString("/overflow/%1.mp4").arg(i),"media"));
        }
        for(int i=0;i<240;++i)QVERIFY(atomicWrite(root+QString("/accepted/ignored-%1.txt").arg(i),"ignored"));
        QString deep=root;
        for(int depth=1;depth<=6;++depth){deep+="/level"+QString::number(depth);QVERIFY(QDir().mkpath(deep));QVERIFY(atomicWrite(deep+"/depth-"+QString::number(depth)+".pdf","pdf"));}
        const auto index=indexWorkspace(root);
        int accepted=0,overflow=0;bool five=false,six=false;
        for(const auto &entry:index.entries){if(entry.directory)continue;if(entry.path.contains("/accepted/"))++accepted;if(entry.path.contains("/overflow/"))++overflow;five|=entry.path.endsWith("depth-5.pdf");six|=entry.path.endsWith("depth-6.pdf");QVERIFY(!entry.path.endsWith(".txt"));}
        QCOMPARE(accepted,200);QCOMPARE(overflow,0);QVERIFY(five);QVERIFY(!six);
        QVERIFY(index.notices.join('\n').contains("200"));QVERIFY(index.notices.join('\n').contains("5"));
        QVERIFY(!index.directories.contains(deep));
        auto cancel=std::make_shared<std::atomic_bool>(true);QVERIFY(indexWorkspace(root,cancel).entries.isEmpty());
    }

    void mainWindowWorkspaceSplitAndSessionRestore() {
        const QString config=QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)+"/state.sqlite3";
        {StateStore reset(config);reset.set("window",QVariantMap{});}
        {
            MainWindow window;
            window.openWorkspace(QStringLiteral(FIXTURE_DIR));
            window.openDocument(fixture("sample.pdf"),0);
            window.splitWorkspace();
            window.openDocument(fixture("sample.md"),1);
            window.show();
            auto *shell=window.findChild<QWidget *>("workbenchShell");
            QVERIFY(shell);
            QCursor::setPos(shell->mapToGlobal(QPoint(shell->width()/2,shell->height()/2)));
            QVERIFY(!window.directoryDrawerVisible());
            QCursor::setPos(shell->mapToGlobal(QPoint(shell->width()-3,shell->height()/2)));
            QTRY_VERIFY_WITH_TIMEOUT(window.directoryDrawerVisible(),2000);
            QTest::qWait(200);
            QCursor::setPos(shell->mapToGlobal(QPoint(40,40)));
            QTRY_VERIFY_WITH_TIMEOUT(!window.directoryDrawerVisible(),2000);
            window.setDirectoryDrawerVisible(true);
            auto *pin=window.findChild<QPushButton *>("directoryPin");QVERIFY(pin);pin->setChecked(true);
            QCOMPARE(window.paneCount(),2);
            QCOMPARE(window.tabCount(0),1); QCOMPARE(window.tabCount(1),1);
            auto *search=window.findChild<QLineEdit *>("workspaceSearch");
            auto *tree=window.findChild<QTreeView *>("workspaceTree");
            QVERIFY(search && tree);
            QTRY_COMPARE_WITH_TIMEOUT(tree->model()->rowCount(tree->rootIndex()),6,10000);
            search->setText("sample.pdf");
            QTRY_COMPARE_WITH_TIMEOUT(tree->model()->rowCount(tree->rootIndex()),1,10000);
            QVERIFY(tree->model()->index(0,0,tree->rootIndex()).data().toString().contains("sample.pdf"));
            const QModelIndex match=tree->model()->index(0,0,tree->rootIndex());
            tree->scrollTo(match);
            QTest::qWait(200);
            QTest::mouseClick(tree->viewport(),Qt::LeftButton,Qt::NoModifier,tree->visualRect(match).center());
            QTest::mouseDClick(tree->viewport(),Qt::LeftButton,Qt::NoModifier,tree->visualRect(match).center());
            QTRY_COMPARE(window.tabCount(1),2);
            search->clear();
            QTRY_COMPARE_WITH_TIMEOUT(tree->model()->rowCount(tree->rootIndex()),6,10000);
            QVERIFY(window.close());
        }
        MainWindow restored;
        QCOMPARE(restored.workspace(),QFileInfo(QStringLiteral(FIXTURE_DIR)).canonicalFilePath());
        QCOMPARE(restored.paneCount(),2);
        QCOMPARE(restored.tabCount(0),1); QCOMPARE(restored.tabCount(1),2);
        QVERIFY(restored.close());
    }
};

QTEST_MAIN(WorkbenchTest)
#include "test_workbench.moc"
