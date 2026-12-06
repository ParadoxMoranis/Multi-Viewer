#include "markdown_viewer.h"
#include <QCoreApplication>
#include <QDebug>
#include <QSet>
#include <QBuffer>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMutex>
#include <QMutexLocker>
#include <QPainter>
#include <QPaintEvent>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QSaveFile>
#include <QSemaphore>
#include <QSplitter>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextBrowser>
#include <QThreadPool>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <stdexcept>

struct MarkdownHeading { QString title; int line = 0; int level = 1; };
struct MarkdownRenderResult {
    QString html;
    QString error;
    QStringList dependencies;
    QVector<MarkdownHeading> headings;
    bool cacheHit = false;
};

namespace {
constexpr qsizetype MaxSource = 16 * 1024 * 1024;
constexpr qsizetype MaxImage = 24 * 1024 * 1024;
constexpr qsizetype MaxOutput = 64 * 1024 * 1024;
const QString Reader = QStringLiteral("gfm-raw_html-yaml_metadata_block+sourcepos");
using Cancellation = std::shared_ptr<std::atomic_bool>;
QSemaphore &workerSlots() { static QSemaphore value(4); return value; }
QThreadPool &pool() {
    static QThreadPool value;
    static const bool configured = [] { value.setMaxThreadCount(2); value.setExpiryTimeout(15000); return true; }();
    Q_UNUSED(configured);
    return value;
}
thread_local QDeadlineTimer operationDeadline(QDeadlineTimer::Forever);
void checkCancelled(const Cancellation &cancel) {
    if (QCoreApplication::closingDown() || (cancel && cancel->load(std::memory_order_relaxed))) throw std::runtime_error("Markdown rendering cancelled");
    if (operationDeadline.hasExpired()) throw std::runtime_error("Markdown rendering exceeded its time budget");
}
QString sha(const QByteArray &bytes) { return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()); }
QString cacheDirectory() {
    const QString path = QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).filePath(QStringLiteral("markdown-pandoc-v5"));
    if (!QDir().mkpath(path)) throw std::runtime_error("Cannot create Markdown cache directory");
    return path;
}
QByteArray readFile(const QString &path, qsizetype limit) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error((path + QStringLiteral(": ") + file.errorString()).toStdString());
    if (file.size() > limit) throw std::runtime_error((path + QStringLiteral(" exceeds the configured size limit")).toStdString());
    const QByteArray bytes = file.readAll();
    if (bytes.size() != file.size()) throw std::runtime_error((QStringLiteral("Incomplete read: ") + path).toStdString());
    return bytes;
}
QByteArray cacheRead(const QString &key) {
    const QString path = QDir(cacheDirectory()).filePath(key);
    if (!QFileInfo::exists(path)) return {};
    return readFile(path, MaxOutput);
}
void cacheWrite(const QString &key, const QByteArray &bytes) {
    QString error;
    if (!atomicWrite(QDir(cacheDirectory()).filePath(key), bytes, &error)) throw std::runtime_error(error.toStdString());
}
void pruneCache() {
    static QMutex mutex;
    QMutexLocker lock(&mutex);
    QDir dir(cacheDirectory());
    const auto files = dir.entryInfoList(QDir::Files, QDir::Time);
    qint64 total = 0;
    for (qsizetype i = 0; i < files.size(); ++i) {
        total += files[i].size();
        if (i >= 512 || total > 192 * 1024 * 1024) QFile::remove(files[i].absoluteFilePath());
    }
}
QByteArray run(const QString &program, const QStringList &arguments, const QByteArray &input,
               const QString &workingDirectory, int timeout, const Cancellation &cancel = {}) {
    checkCancelled(cancel);
    const QString executable = QStandardPaths::findExecutable(program);
    if (executable.isEmpty()) throw std::runtime_error((program + QStringLiteral(" executable is not installed")).toStdString());
    QProcess process;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("openin_any"), QStringLiteral("r"));
    environment.insert(QStringLiteral("openout_any"), QStringLiteral("p"));
    environment.insert(QStringLiteral("shell_escape"), QStringLiteral("f"));
    process.setProcessEnvironment(environment);
    process.setWorkingDirectory(workingDirectory);
    process.start(executable, arguments);
    if (!process.waitForStarted(5000)) throw std::runtime_error((QStringLiteral("Cannot start ") + program + QStringLiteral(": ") + process.errorString()).toStdString());
    if (!input.isEmpty() && process.write(input) != input.size()) {
        process.kill(); process.waitForFinished(); throw std::runtime_error("Cannot write native renderer input");
    }
    process.closeWriteChannel();
    QElapsedTimer timer; timer.start();
    while (!process.waitForFinished(100)) {
        if (QCoreApplication::closingDown() || operationDeadline.hasExpired() || (cancel && cancel->load(std::memory_order_relaxed)) || timer.elapsed() >= timeout) {
            process.kill(); process.waitForFinished();
            checkCancelled(cancel);
            throw std::runtime_error((program + QStringLiteral(" timed out")).toStdString());
        }
        if (process.bytesAvailable() > MaxOutput) { process.kill(); process.waitForFinished(); throw std::runtime_error("Native renderer output exceeds 64 MiB"); }
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        throw std::runtime_error((program + QStringLiteral(" failed: ") + QString::fromUtf8(process.readAllStandardError().right(5000)) + QString::fromUtf8(process.readAllStandardOutput().right(2000))).toStdString());
    const QByteArray result = process.readAllStandardOutput();
    if (result.size() > MaxOutput) throw std::runtime_error("Native renderer output exceeds 64 MiB");
    return result;
}
QJsonObject parse(const QString &source, const QString &workspace, const Cancellation &cancel) {
    const QByteArray input = source.toUtf8();
    if (input.size() > MaxSource) throw std::runtime_error("Markdown source exceeds 16 MiB");
    const QString key = sha(QByteArrayLiteral("ast-v5\0") + input) + QStringLiteral(".json");
    QByteArray bytes = cacheRead(key);
    if (bytes.isEmpty()) {
        // GFM does not implement raw_tex at all: requesting -raw_tex is rejected by Pandoc.
        bytes = run(QStringLiteral("pandoc"), {QStringLiteral("--from=") + Reader, QStringLiteral("--to=json"), QStringLiteral("--sandbox")}, input, workspace, 30000, cancel);
        cacheWrite(key, bytes);
    }
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) throw std::runtime_error("Pandoc returned an invalid document AST");
    auto object = document.object();
    object.insert(QStringLiteral("meta"), QJsonObject{}); // Source metadata must never supply TeX header-includes or engine options.
    return object;
}
QString plainText(const QJsonValue &value) {
    if (value.isArray()) { QString result; for (const auto &child : value.toArray()) result += plainText(child); return result; }
    if (!value.isObject()) return {};
    const auto node = value.toObject(); const QString type = node.value(QStringLiteral("t")).toString();
    if (type == QStringLiteral("Str")) return node.value(QStringLiteral("c")).toString();
    if (type == QStringLiteral("Space") || type == QStringLiteral("SoftBreak") || type == QStringLiteral("LineBreak")) return QStringLiteral(" ");
    const auto content = node.value(QStringLiteral("c"));
    if (type == QStringLiteral("Code") || type == QStringLiteral("Math")) return content.toArray().at(1).toString();
    return plainText(content);
}
void validateMath(const QString &tex) {
    if (tex.size() > 24000 || tex.contains(QStringLiteral("^^")) || tex.contains(QChar::Null)) throw std::runtime_error("Unsafe or oversized TeX formula");
    // TeX is a programming language. Permit mathematical commands, never arbitrary primitives/macros.
    static const QSet<QString> allowed = [] {
        const QString names = QStringLiteral("frac dfrac tfrac cfrac sqrt root over atop choose binom dbinom tbinom genfrac left right middle big Big bigg Bigg bigl bigr Bigl Bigr biggl biggr Biggl Biggr limits nolimits displaylimits displaystyle textstyle scriptstyle scriptscriptstyle text textrm textsf texttt textnormal textup textit textbf emph mathrm mathsf mathtt mathnormal mathit mathbf mathcal mathbb mathfrak boldsymbol operatorname overset underset stackrel overline underline overbrace underbrace widehat widetilde hat check breve acute grave tilde bar vec dot ddot dddot ddddot phantom hphantom vphantom smash strut rule raisebox hspace vspace quad qquad enspace thinspace medspace thickspace negthinspace mspace mathstrut mathop mathrel mathbin mathord mathopen mathclose mathpunct substack sideset color textcolor begin end label tag notag nonumber newline cr boxed fbox ensuremath alpha beta gamma delta epsilon varepsilon zeta eta theta vartheta iota kappa lambda mu nu xi omicron pi varpi rho varrho sigma varsigma tau upsilon phi varphi chi psi omega Gamma Delta Theta Lambda Xi Pi Sigma Upsilon Phi Psi Omega aleph beth gimel daleth ell hbar imath jmath wp Re Im partial nabla infty emptyset varnothing forall exists nexists neg top bot angle measuredangle triangle square Box Diamond diamondsuit heartsuit clubsuit spadesuit prime backprime degree perp parallel mid nmid nparallel land lor wedge vee bigwedge bigvee cap cup bigcap bigcup uplus biguplus sqcap sqcup bigsqcup setminus smallsetminus subset supset subseteq supseteq nsubseteq nsupseteq subsetneq supsetneq in ni notin ne neq le leq ge geq ll gg lesssim gtrsim approx sim simeq cong equiv asymp propto prec succ preceq succeq preccurlyeq succcurlyeq doteq triangleq coloneqq times div cdot ast star circ bullet oplus ominus otimes oslash odot bigoplus bigotimes bigodot dagger ddagger pm mp sum prod coprod int iint iiint iiiint oint oiint oiiint integral smallint sin cos tan cot sec csc arcsin arccos arctan sinh cosh tanh coth log ln lg exp lim limsup liminf sup inf max min det gcd Pr arg dim hom ker deg bmod pmod mod pod lvert rvert lVert rVert vert Vert langle rangle lfloor rfloor lceil rceil lbrace rbrace backslash slash ldots cdots vdots ddots dots dotsc dotsb dotsm dotsi dotso to gets mapsto longmapsto rightarrow leftarrow leftrightarrow Rightarrow Leftarrow Leftrightarrow longrightarrow longleftarrow longleftrightarrow Longrightarrow Longleftarrow Longleftrightarrow hookrightarrow hookleftarrow uparrow downarrow updownarrow Uparrow Downarrow Updownarrow nearrow searrow swarrow nwarrow rightharpoonup rightharpoondown leftharpoonup leftharpoondown rightleftharpoons xrightarrow xleftarrow iff implies impliedby not cancel bcancel xcancel mathring complement therefore because checkmark percent cent pounds S P AA aa o O oe OE ss LaTeX TeX boxed cases matrix pmatrix bmatrix Bmatrix vmatrix Vmatrix aligned gathered split array align alignat gather multline eqref ref numberwithin hdotsfor hline cline multicolumn rowcolor cellcolor blacktriangle blacktriangledown blacksquare blacklozenge lozenge triangleleft triangleright bigtriangleup bigtriangledown trianglesim trianglesleq textbackslash textasciitilde textasciicircum textunderscore textbraceleft textbraceright textdollar textpercent textampersand texthash");
        const auto parts = names.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        return QSet<QString>(parts.cbegin(), parts.cend());
    }();
    static const QSet<QString> environments{QStringLiteral("matrix"), QStringLiteral("pmatrix"), QStringLiteral("bmatrix"), QStringLiteral("Bmatrix"), QStringLiteral("vmatrix"), QStringLiteral("Vmatrix"), QStringLiteral("smallmatrix"), QStringLiteral("cases"), QStringLiteral("aligned"), QStringLiteral("alignedat"), QStringLiteral("gathered"), QStringLiteral("split"), QStringLiteral("array"), QStringLiteral("align"), QStringLiteral("align*"), QStringLiteral("gather"), QStringLiteral("gather*"), QStringLiteral("equation"), QStringLiteral("equation*")};
    static const QRegularExpression command(QStringLiteral("\\\\([A-Za-z]+|.)"), QRegularExpression::DotMatchesEverythingOption);
    auto it = command.globalMatch(tex);
    while (it.hasNext()) {
        const auto match = it.next(); const QString name = match.captured(1);
        if (name.size() == 1 && !name[0].isLetter()) continue;
        if (!allowed.contains(name)) throw std::runtime_error((QStringLiteral("Unsupported or unsafe TeX command: \\") + name).toStdString());
        if (name == QStringLiteral("begin") || name == QStringLiteral("end")) {
            const auto environment = QRegularExpression(QStringLiteral("^\\s*\\{([^}]+)\\}")).match(tex.mid(match.capturedEnd()));
            if (!environment.hasMatch() || !environments.contains(environment.captured(1))) throw std::runtime_error("Unsafe TeX environment");
        }
    }
    if (QRegularExpression(QStringLiteral("\\\\(?:begin|end)\\s*\\{array\\}\\s*\\{[^}]*[!>@]" )).match(tex).hasMatch()) throw std::runtime_error("Unsafe TeX array specification");
}
QByteArray formulaPng(const QString &tex, bool display, const Cancellation &cancel) {
    validateMath(tex);
    const QString key = sha(QByteArrayLiteral("formula-v5") + (display ? "display" : "inline") + tex.toUtf8()) + QStringLiteral(".png");
    if (const auto hit = cacheRead(key); hit.startsWith("\x89PNG")) return hit;
    QTemporaryDir temp;
    if (!temp.isValid()) throw std::runtime_error("Cannot create formula work directory");
    const QString document = QStringLiteral("\\documentclass[border=2pt]{standalone}\n\\usepackage{amsmath,amssymb,fontspec,xeCJK,xcolor,cancel}\n\\setmainfont{Noto Serif}\n\\setCJKmainfont{Noto Serif CJK SC}\n\\begin{document}\n$") + (display ? QStringLiteral("\\displaystyle ") : QString()) + tex + QStringLiteral("$\n\\end{document}\n");
    QString error;
    if (!atomicWrite(QDir(temp.path()).filePath(QStringLiteral("math.tex")), document.toUtf8(), &error)) throw std::runtime_error(error.toStdString());
    run(QStringLiteral("xelatex"), {QStringLiteral("-no-shell-escape"), QStringLiteral("-halt-on-error"), QStringLiteral("-interaction=nonstopmode"), QStringLiteral("math.tex")}, {}, temp.path(), 30000, cancel);
    run(QStringLiteral("pdftoppm"), {QStringLiteral("-png"), QStringLiteral("-singlefile"), QStringLiteral("-r"), QStringLiteral("144"), QDir(temp.path()).filePath(QStringLiteral("math.pdf")), QDir(temp.path()).filePath(QStringLiteral("math"))}, {}, temp.path(), 20000, cancel);
    const QByteArray png = readFile(QDir(temp.path()).filePath(QStringLiteral("math.png")), MaxImage);
    if (!png.startsWith("\x89PNG")) throw std::runtime_error("Formula renderer did not produce a PNG");
    cacheWrite(key, png);
    return png;
}
QString imageUrl(const QByteArray &png) { return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64()); }
QByteArray safeImage(const QByteArray &bytes) {
    QBuffer buffer; buffer.setData(bytes); buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    if (reader.format().isEmpty()) throw std::runtime_error("Unsupported local image format");
    const QSize size = reader.size();
    if (!size.isValid() || size.width() > 12000 || size.height() > 12000 || qint64(size.width()) * size.height() > 32000000) throw std::runtime_error("Image is invalid or exceeds 32 megapixels");
    const QImage image = reader.read();
    if (image.isNull()) throw std::runtime_error((QStringLiteral("Cannot decode local image: ") + reader.errorString()).toStdString());
    QByteArray png; QBuffer output(&png); output.open(QIODevice::WriteOnly);
    if (!image.save(&output, "PNG") || png.size() > MaxImage) throw std::runtime_error("Cannot encode local image within 24 MiB");
    return png;
}
struct Prepared {
    QJsonObject ast;
    QStringList dependencies;
    QVector<MarkdownHeading> headings;
    QString key;
};
void walk(QJsonValue &value, Prepared &prepared, const QString &workspace, bool html, const Cancellation &cancel, int depth = 0) {
    checkCancelled(cancel);
    if (depth > 256) throw std::runtime_error("Markdown nesting exceeds 256 levels");
    if (value.isArray()) { auto array = value.toArray(); for (qsizetype i = 0; i < array.size(); ++i) { QJsonValue child = array.at(i); walk(child, prepared, workspace, html, cancel, depth + 1); array[i] = child; } value = array; return; }
    if (!value.isObject()) return;
    auto object = value.toObject(); const QString type = object.value(QStringLiteral("t")).toString(); auto content = object.value(QStringLiteral("c"));
    if (type == QStringLiteral("RawInline") || type == QStringLiteral("RawBlock")) throw std::runtime_error("Unexpected raw executable node in Markdown input");
    if (type == QStringLiteral("Header")) {
        const auto fields = content.toArray(); const auto attributes = fields.at(1).toArray(); int line = 0;
        for (const auto &attribute : attributes.at(2).toArray()) { const auto pair = attribute.toArray(); if (pair.at(0).toString() == QStringLiteral("data-pos")) line = qMax(0, pair.at(1).toString().section(QLatin1Char(':'), 0, 0).toInt() - 1); }
        prepared.headings.push_back({plainText(fields.at(2)), line, fields.at(0).toInt()});
    }
    if (type == QStringLiteral("Math")) {
        const auto fields = content.toArray(); const QString tex = fields.at(1).toString(); validateMath(tex);
        if (html) {
            const bool display = fields.at(0).toObject().value(QStringLiteral("t")).toString() == QStringLiteral("DisplayMath");
            const auto png = formulaPng(tex, display, cancel);
            QImageReader reader; QBuffer buffer; buffer.setData(png); buffer.open(QIODevice::ReadOnly); reader.setDevice(&buffer); const QSize size = reader.size() / 2;
            const QString image = QStringLiteral("<img src=\"%1\" alt=\"%2\" width=\"%3\" height=\"%4\" style=\"vertical-align:middle\" />").arg(imageUrl(png), tex.toHtmlEscaped()).arg(qMax(1, size.width())).arg(qMax(1, size.height()));
            object = {{QStringLiteral("t"), QStringLiteral("RawInline")}, {QStringLiteral("c"), QJsonArray{QStringLiteral("html"), image}}};
            value = object; return;
        }
    }
    if (type == QStringLiteral("Image")) {
        auto fields = content.toArray(); auto target = fields.at(2).toArray(); const QUrl url(target.at(0).toString());
        QByteArray bytes; QString identity;
        if (url.scheme() == QStringLiteral("data")) {
            const QString data = target.at(0).toString(); const int comma = data.indexOf(QLatin1Char(','));
            if (comma < 0 || !data.left(comma).startsWith(QStringLiteral("data:image/")) || !data.left(comma).endsWith(QStringLiteral(";base64")) || data.size() > MaxImage * 2) throw std::runtime_error("Invalid image data URL");
            bytes = QByteArray::fromBase64(data.mid(comma + 1).toLatin1()); identity = sha(bytes);
        } else {
            if (!url.scheme().isEmpty() && !url.isLocalFile()) throw std::runtime_error("Remote Markdown images are disabled; use a local image");
            const QString file = QFileInfo(url.isLocalFile() ? url.toLocalFile() : QDir(workspace).absoluteFilePath(url.path())).absoluteFilePath();
            prepared.dependencies.push_back(file); bytes = readFile(file, MaxImage); identity = file + QLatin1Char(':') + sha(bytes);
        }
        const QString key = sha(QByteArrayLiteral("image-v5") + identity.toUtf8()) + QStringLiteral(".png");
        QByteArray png = cacheRead(key); if (png.isEmpty()) { png = safeImage(bytes); cacheWrite(key, png); }
        if (html) target[0] = imageUrl(png);
        else target[0] = QDir(cacheDirectory()).filePath(key);
        fields[2] = target; content = fields;
    }
    if (type == QStringLiteral("Link")) {
        auto fields = content.toArray(); auto target = fields.at(2).toArray(); const QUrl url(target.at(0).toString());
        if (!url.scheme().isEmpty() && url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https") && url.scheme() != QStringLiteral("mailto")) { target[0] = QStringLiteral("#"); fields[2] = target; content = fields; }
    }
    walk(content, prepared, workspace, html, cancel, depth + 1);
    if (object.contains(QStringLiteral("c"))) object.insert(QStringLiteral("c"), content);
    value = object;
}
Prepared prepare(const QString &source, const QString &workspace, bool html, const Cancellation &cancel) {
    Prepared prepared; prepared.ast = parse(source, workspace, cancel);
    QJsonValue blocks = prepared.ast.value(QStringLiteral("blocks")); walk(blocks, prepared, workspace, html, cancel);
    prepared.ast.insert(QStringLiteral("blocks"), blocks);
    prepared.dependencies.removeDuplicates();
    prepared.key = sha(QByteArrayLiteral("writer-v5") + (html ? "html" : "pdf") + workspace.toUtf8() + QJsonDocument(prepared.ast).toJson(QJsonDocument::Compact));
    return prepared;
}
QString compatibleHtml(QString html) {
    const QHash<QString, QString> colors{{"kw", "#007020"}, {"dt", "#902000"}, {"dv", "#40a070"}, {"bn", "#40a070"}, {"fl", "#40a070"}, {"ch", "#4070a0"}, {"st", "#4070a0"}, {"co", "#607d8b"}, {"ot", "#007020"}, {"al", "#ff0000"}, {"fu", "#06287e"}, {"er", "#ff0000"}, {"cn", "#880000"}, {"op", "#666666"}, {"bu", "#007020"}, {"pp", "#bc7a00"}, {"im", "#008000"}, {"va", "#19177c"}, {"ss", "#bb6688"}};
    for (auto it = colors.cbegin(); it != colors.cend(); ++it) html.replace(QStringLiteral("<span class=\"") + it.key() + QStringLiteral("\">"), QStringLiteral("<span style=\"color:") + it.value() + QStringLiteral("\">"));
    html.replace(QRegularExpression(QStringLiteral("<input[^>]*checked[^>]*/?>")), QStringLiteral("<span>☑ </span>"));
    html.replace(QRegularExpression(QStringLiteral("<input[^>]*/?>")), QStringLiteral("<span>☐ </span>"));
    html.replace(QStringLiteral("<table>"), QStringLiteral("<table border=\"1\" cellspacing=\"0\" cellpadding=\"5\">"));
    const QString style = QStringLiteral("<style>body{font-family:'Noto Sans CJK SC';line-height:1.6}pre{background-color:#f3f4f6;white-space:pre-wrap}code{font-family:'Noto Sans Mono CJK SC'}th{background-color:#e9edf2}td,th{padding:5px}blockquote{color:#526175}img{max-width:100%}</style>");
    html.replace(QStringLiteral("</head>"), style + QStringLiteral("</head>"));
    return html;
}
MarkdownRenderResult render(const QString &source, const QString &workspace, const Cancellation &cancel) {
    operationDeadline = QDeadlineTimer(30000);
    MarkdownRenderResult result;
    try {
        auto prepared = prepare(source, workspace, true, cancel); result.dependencies = prepared.dependencies; result.headings = prepared.headings;
        const QString key = prepared.key + QStringLiteral(".html"); QByteArray bytes = cacheRead(key); result.cacheHit = !bytes.isEmpty();
        if (bytes.isEmpty()) {
            bytes = run(QStringLiteral("pandoc"), {QStringLiteral("--from=json"), QStringLiteral("--to=html5"), QStringLiteral("--standalone"), QStringLiteral("--wrap=none"), QStringLiteral("--syntax-highlighting=tango"), QStringLiteral("--sandbox")}, QJsonDocument(prepared.ast).toJson(QJsonDocument::Compact), workspace, 30000, cancel);
            bytes = compatibleHtml(QString::fromUtf8(bytes)).toUtf8(); cacheWrite(key, bytes); pruneCache();
        }
        result.html = QString::fromUtf8(bytes);
    } catch (const std::exception &error) { result.error = QString::fromUtf8(error.what()); }
    return result;
}
QByteArray renderPdf(const QString &source, const QString &workspace, const Cancellation &cancel) {
    operationDeadline = QDeadlineTimer(120000);
    auto prepared = prepare(source, workspace, false, cancel);
    const QString key = prepared.key + QStringLiteral(".pdf"); const QByteArray hit = cacheRead(key); if (hit.startsWith("%PDF-")) return hit;
    QTemporaryDir temp; if (!temp.isValid()) throw std::runtime_error("Cannot create PDF export directory");
    const QString destination = QDir(temp.path()).filePath(QStringLiteral("document.pdf"));
    run(QStringLiteral("pandoc"), {QStringLiteral("--from=json"), QStringLiteral("--to=latex"), QStringLiteral("--standalone"), QStringLiteral("--pdf-engine=xelatex"), QStringLiteral("--pdf-engine-opt=-no-shell-escape"), QStringLiteral("--pdf-engine-opt=-halt-on-error"), QStringLiteral("--resource-path=") + cacheDirectory(), QStringLiteral("--variable=mainfont:Noto Serif"), QStringLiteral("--variable=CJKmainfont:Noto Serif CJK SC"), QStringLiteral("--variable=CJKsansfont:Noto Sans CJK SC"), QStringLiteral("--variable=monofont:Noto Sans Mono CJK SC"), QStringLiteral("--variable=geometry:margin=20mm"), QStringLiteral("--syntax-highlighting=tango"), QStringLiteral("--output=") + destination}, QJsonDocument(prepared.ast).toJson(QJsonDocument::Compact), workspace, 120000, cancel);
    const QByteArray bytes = readFile(destination, MaxOutput); if (!bytes.startsWith("%PDF-")) throw std::runtime_error("Pandoc/XeLaTeX produced an invalid PDF");
    cacheWrite(key, bytes); pruneCache(); return bytes;
}
class NativeMarkdownBrowser final : public QTextBrowser {
public:
    using QTextBrowser::QTextBrowser;
protected:
    QVariant loadResource(int type, const QUrl &url) override {
        if (type != QTextDocument::ImageResource) return {};
        const QString text = url.toString();
        if (!text.startsWith(QStringLiteral("data:image/png;base64,")) || text.size() > MaxImage * 2) return {};
        const QImage image = QImage::fromData(QByteArray::fromBase64(text.mid(22).toLatin1()), "PNG");
        return image.isNull() ? QVariant{} : QVariant::fromValue(image);
    }
};
}

class LineNumberGutter final : public QWidget {
public:
    explicit LineNumberGutter(LineNumberEdit *editor) : QWidget(editor), editor_(editor) {}
    QSize sizeHint() const override { return QSize(editor_->gutterWidth(), 0); }
protected:
    void paintEvent(QPaintEvent *event) override { editor_->paintGutter(event); }
private:
    LineNumberEdit *editor_;
};
LineNumberEdit::LineNumberEdit(QWidget *parent) : QPlainTextEdit(parent), gutter_(new LineNumberGutter(this)) {
    setLineWrapMode(QPlainTextEdit::NoWrap); setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    connect(this, &QPlainTextEdit::blockCountChanged, this, [this] { updateGutterGeometry(); });
    connect(this, &QPlainTextEdit::updateRequest, this, [this](const QRect &rect, int dy) { if (dy) gutter_->scroll(0, dy); else gutter_->update(0, rect.y(), gutter_->width(), rect.height()); });
    updateGutterGeometry();
}
int LineNumberEdit::gutterWidth() const { return 12 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * qMax(2, QString::number(blockCount()).size()); }
void LineNumberEdit::updateGutterGeometry() { setViewportMargins(gutterWidth(), 0, 0, 0); const QRect rect = contentsRect(); gutter_->setGeometry(rect.left(), rect.top(), gutterWidth(), rect.height()); gutter_->update(); }
void LineNumberEdit::resizeEvent(QResizeEvent *event) { QPlainTextEdit::resizeEvent(event); updateGutterGeometry(); }
void LineNumberEdit::paintGutter(QPaintEvent *event) {
    QPainter painter(gutter_); painter.fillRect(event->rect(), QColor(QStringLiteral("#f2f4f7")));
    QTextBlock block = firstVisibleBlock(); int number = block.blockNumber(); int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    while (block.isValid() && top <= event->rect().bottom()) {
        const int height = qRound(blockBoundingRect(block).height());
        if (block.isVisible() && top + height >= event->rect().top()) { painter.setPen(QColor(QStringLiteral("#768396"))); painter.drawText(0, top, gutter_->width() - 5, fontMetrics().height(), Qt::AlignRight, QString::number(number + 1)); }
        block = block.next(); top += height; ++number;
    }
}
MarkdownHighlighter::MarkdownHighlighter(QTextDocument *document) : QSyntaxHighlighter(document) {
    auto add = [this](const QString &pattern, const QString &color, bool bold = false) { QTextCharFormat format; format.setForeground(QColor(color)); if (bold) format.setFontWeight(QFont::Bold); formats_.push_back({QRegularExpression(pattern), format}); };
    add(QStringLiteral("^ {0,3}#{1,6}[^\\n]*"), QStringLiteral("#275dad"), true);
    add(QStringLiteral("^ {0,3}(?:[-+*]|[0-9]+\\.)\\s+"), QStringLiteral("#8a38a8"), true);
    add(QStringLiteral("^ {0,3}>[^\\n]*"), QStringLiteral("#607d8b"));
    add(QStringLiteral("`+[^`\\n]+`+"), QStringLiteral("#a31515"));
    add(QStringLiteral("\\*\\*[^*]+\\*\\*|__[^_]+__"), QStringLiteral("#8a38a8"), true);
    add(QStringLiteral("!?\\[[^]]*\\]\\([^)]*\\)"), QStringLiteral("#26734d"));
    add(QStringLiteral("\\$\\$?[^$]+\\$\\$?"), QStringLiteral("#006b5c"));
}
void MarkdownHighlighter::highlightBlock(const QString &text) {
    static const QRegularExpression fence(QStringLiteral("^ {0,3}(`{3,}|~{3,})(.*)$"));
    const auto marker = fence.match(text);
    const int previous = previousBlockState();
    const bool fenced = previous > 0;
    const int character = fenced ? (previous & 1) : (marker.captured(1).startsWith(QLatin1Char('~')) ? 1 : 0);
    const int length = fenced ? previous >> 1 : marker.captured(1).size();
    const bool closing = fenced && marker.hasMatch() && (marker.captured(1).startsWith(QLatin1Char('~')) ? 1 : 0) == character && marker.captured(1).size() >= length && marker.captured(2).trimmed().isEmpty();
    if (fenced || marker.hasMatch()) {
        QTextCharFormat code; code.setForeground(QColor(QStringLiteral("#6a3e00"))); code.setBackground(QColor(QStringLiteral("#f3f4f6"))); setFormat(0, text.size(), code);
        setCurrentBlockState(closing ? 0 : (length << 1) | character);
        if (!marker.hasMatch()) {
            const QRegularExpression tokens(QStringLiteral("\\b(?:if|else|for|while|return|class|struct|const|auto|int|void|public|private|def|import|from|True|False|null|true|false|let|function)\\b|\"(?:\\\\.|[^\"\\\\])*\"|'(?:\\\\.|[^'\\\\])*'|//.*$|#.*$"));
            auto it = tokens.globalMatch(text); while (it.hasNext()) { const auto match = it.next(); QTextCharFormat token; token.setForeground(QColor(match.captured().startsWith(QLatin1Char('"')) || match.captured().startsWith(QLatin1Char('\'')) ? QStringLiteral("#4070a0") : QStringLiteral("#007020"))); setFormat(match.capturedStart(), match.capturedLength(), token); }
        }
        return;
    }
    setCurrentBlockState(0);
    for (const auto &entry : formats_) { auto matches = entry.first.globalMatch(text); while (matches.hasNext()) { const auto match = matches.next(); setFormat(match.capturedStart(), match.capturedLength(), entry.second); } }
}
MarkdownViewer::MarkdownViewer(QString path, StateStore *state, QWidget *parent)
    : DocumentViewer(std::move(path), state, parent), editor_(new LineNumberEdit(this)), outline_(new QTreeWidget(this)), preview_(new NativeMarkdownBrowser(this)), timer_(new QTimer(this)), highlighter_(new MarkdownHighlighter(editor_->document())), watcher_(new QFileSystemWatcher(this)), stopping_(std::make_shared<std::atomic_bool>(false)) {
    outline_->setHeaderHidden(true); outline_->setMinimumWidth(100); preview_->setOpenExternalLinks(false); preview_->setOpenLinks(false);
    editor_->setObjectName(QStringLiteral("markdownSource")); preview_->setObjectName(QStringLiteral("markdownPreview")); outline_->setObjectName(QStringLiteral("markdownOutline"));
    preview_->document()->setDefaultFont(QFont(QStringLiteral("Noto Sans CJK SC"), 11));
    editor_->setPlainText(QString::fromUtf8(readFile(this->path(), MaxSource)));
    connect(editor_, &QPlainTextEdit::textChanged, this, [this] { setDirty(true); scheduleRender(); });
    connect(outline_, &QTreeWidget::itemActivated, this, &MarkdownViewer::jumpToHeading);
    connect(timer_, &QTimer::timeout, this, &MarkdownViewer::renderAsync); timer_->setSingleShot(true); timer_->setInterval(350);
    connect(watcher_, &QFileSystemWatcher::fileChanged, this, &MarkdownViewer::assetsChanged);
    connect(watcher_, &QFileSystemWatcher::directoryChanged, this, &MarkdownViewer::assetsChanged);
    auto *split = new QSplitter(this);
    split->setObjectName("markdownEditorPreviewSplit");
    split->addWidget(editor_); split->addWidget(preview_);
    split->setStretchFactor(0,1); split->setStretchFactor(1,1);
    split->setSizes({450,550});
    auto *outer = new QSplitter(this);
    outer->addWidget(outline_); outer->addWidget(split);
    outline_->setMaximumWidth(180);
    outer->setStretchFactor(0,0); outer->setStretchFactor(1,1);
    outer->setSizes({130,870});
    auto *button = new QPushButton(tr("Export…"), this); connect(button, &QPushButton::clicked, this, &MarkdownViewer::exportDialog);
    auto *outlineToggle = new QPushButton(tr("Outline"),this); outlineToggle->setCheckable(true); outlineToggle->setChecked(false);
    connect(outlineToggle,&QPushButton::toggled,outline_,&QWidget::setVisible);
    outline_->hide();
    auto *previewToggle = new QPushButton(tr("Preview"),this); previewToggle->setCheckable(true); previewToggle->setChecked(true);
    connect(previewToggle,&QPushButton::toggled,preview_,&QWidget::setVisible);
    auto *name = new QLabel(QFileInfo(this->path()).fileName(),this); name->setToolTip(this->path());
    auto *bar = new QHBoxLayout; bar->addWidget(name); bar->addStretch(); bar->addWidget(outlineToggle); bar->addWidget(previewToggle); bar->addWidget(button);
    auto *layout = new QVBoxLayout(this); layout->addLayout(bar); layout->addWidget(outer);
    renderAsync();
}
MarkdownViewer::~MarkdownViewer() { shutdown(); }
void MarkdownViewer::scheduleRender() {
    if (shuttingDown_) return;
    ++generation_;
    if (renderCancellation_) renderCancellation_->store(true, std::memory_order_relaxed);
    pending_ = true; timer_->start();
}
void MarkdownViewer::assetsChanged(const QString &) { scheduleRender(); }
void MarkdownViewer::jumpToHeading(QTreeWidgetItem *item, int) {
    QTextCursor cursor(editor_->document()); cursor.movePosition(QTextCursor::Start); cursor.movePosition(QTextCursor::Down, QTextCursor::MoveAnchor, item->data(0, Qt::UserRole).toInt()); editor_->setTextCursor(cursor); editor_->setFocus();
}
void MarkdownViewer::renderAsync() {
    if (shuttingDown_) return;
    if (rendering_) { pending_ = true; return; }
    if (!workerSlots().tryAcquire()) { timer_->start(100); return; }
    rendering_ = true; pending_ = false;
    const quint64 generation = generation_;
    const QString source = editor_->toPlainText(); const QString workspace = QFileInfo(path()).absolutePath();
    const auto cancellation = std::make_shared<std::atomic_bool>(false); renderCancellation_ = cancellation;
    auto *future = new QFutureWatcher<MarkdownRenderResult>(this);
    connect(future, &QFutureWatcher<MarkdownRenderResult>::finished, this, [this, future, generation] {
        const auto result = future->result(); future->deleteLater(); rendering_ = false;
        publishPreview(generation, result);
        if (!shuttingDown_ && pending_) timer_->start(0);
    });
    future->setFuture(QtConcurrent::run(&pool(), [source, workspace, cancellation] {
        const auto result = ::render(source, workspace, cancellation); workerSlots().release(); return result;
    }));
}
void MarkdownViewer::publishPreview(quint64 generation, const MarkdownRenderResult &result) {
    if (shuttingDown_ || generation != generation_) return;
    if (!result.error.isEmpty()) { emit statusMessage(result.error); emit renderError(result.error); return; }
    if (result.cacheHit) ++hits_;
    preview_->setHtml(result.html);
    outline_->clear(); QVector<QTreeWidgetItem *> parents(6, nullptr);
    for (const auto &heading : result.headings) {
        const int depth = qBound(1, heading.level, 6); auto *item = new QTreeWidgetItem; item->setText(0, heading.title); item->setData(0, Qt::UserRole, heading.line);
        QTreeWidgetItem *parent = nullptr; for (int i = depth - 2; i >= 0 && !parent; --i) parent = parents[i];
        if (parent) parent->addChild(item); else outline_->addTopLevelItem(item);
        parents[depth - 1] = item; for (int i = depth; i < parents.size(); ++i) parents[i] = nullptr;
    }
    outline_->expandAll();
    const auto files = watcher_->files(); if (!files.isEmpty()) watcher_->removePaths(files);
    const auto directories = watcher_->directories(); if (!directories.isEmpty()) watcher_->removePaths(directories);
    QStringList directoriesToWatch;
    for (const auto &file : result.dependencies) { if (QFileInfo::exists(file)) watcher_->addPath(file); directoriesToWatch.push_back(QFileInfo(file).absolutePath()); }
    directoriesToWatch.removeDuplicates(); if (!directoriesToWatch.isEmpty()) watcher_->addPaths(directoriesToWatch);
    emit previewReady();
}
bool MarkdownViewer::save() {
    QString error; if (!atomicWrite(path(), editor_->toPlainText().toUtf8(), &error)) { emit statusMessage(error); return false; }
    setDirty(false); return true;
}
bool MarkdownViewer::exportTo(const QString &destination) {
    if (shuttingDown_ || exportActive_) return false;
    const QString suffix = QFileInfo(destination).suffix().toLower(); const QString source = editor_->toPlainText();
    if (suffix == QStringLiteral("md") || suffix == QStringLiteral("markdown")) { QString error; const bool ok = atomicWrite(destination, source.toUtf8(), &error); if (!ok) emit statusMessage(error); return ok; }
    if (suffix != QStringLiteral("html") && suffix != QStringLiteral("htm") && suffix != QStringLiteral("pdf")) { emit statusMessage(tr("Unsupported Markdown export format")); return false; }
    if (!workerSlots().tryAcquire()) { emit statusMessage(tr("Markdown render workers are busy; retry export when the preview completes")); return false; }
    exportActive_ = true;
    const QString workspace = QFileInfo(path()).absolutePath(); const auto cancellation = stopping_;
    struct ExportResult { QByteArray bytes; QString error; };
    QFutureWatcher<ExportResult> watcher;
    QEventLoop loop;
    connect(&watcher, &QFutureWatcher<ExportResult>::finished, &loop, &QEventLoop::quit);
    watcher.setFuture(QtConcurrent::run(&pool(), [source, workspace, suffix, cancellation] {
        ExportResult result;
        try {
            if (suffix == QStringLiteral("pdf")) result.bytes = renderPdf(source, workspace, cancellation);
            else { const auto html = ::render(source, workspace, cancellation); if (!html.error.isEmpty()) throw std::runtime_error(html.error.toStdString()); result.bytes = html.html.toUtf8(); }
        } catch (const std::exception &error) { result.error = QString::fromUtf8(error.what()); }
        workerSlots().release(); return result;
    }));
    if (!watcher.isFinished()) loop.exec(QEventLoop::ExcludeUserInputEvents);
    const auto result = watcher.result(); exportActive_ = false;
    if (!result.error.isEmpty()) { emit statusMessage(result.error); return false; }
    QString error; const bool ok = atomicWrite(destination, result.bytes, &error); if (!ok) emit statusMessage(error); return ok;
}
void MarkdownViewer::exportDialog() {
    const QString file = QFileDialog::getSaveFileName(this, tr("Export Markdown"), QFileInfo(path()).absolutePath() + QLatin1Char('/') + QFileInfo(path()).completeBaseName() + QStringLiteral(".pdf"), tr("PDF (*.pdf);;HTML (*.html);;Markdown (*.md)"));
    if (!file.isEmpty() && !exportTo(file)) emit statusMessage(tr("Markdown export failed: %1").arg(file));
}
int MarkdownViewer::cacheHits() const { return hits_; }
void MarkdownViewer::shutdown() {
    if (shuttingDown_) return;
    shuttingDown_ = true; timer_->stop(); stopping_->store(true, std::memory_order_relaxed);
    if (renderCancellation_) renderCancellation_->store(true, std::memory_order_relaxed);
    const auto files = watcher_->files(); if (!files.isEmpty()) watcher_->removePaths(files);
    const auto directories = watcher_->directories(); if (!directories.isEmpty()) watcher_->removePaths(directories);
}
void MarkdownViewer::prewarmWorkspace(const QString &directory) {
    static std::atomic_bool active{false};
    if (active.exchange(true)) return;
    const QString root = QFileInfo(directory).canonicalFilePath();
    if (root.isEmpty() || !workerSlots().tryAcquire()) { active.store(false); return; }
    const auto future = QtConcurrent::run(&pool(), [root] {
        QElapsedTimer elapsed; elapsed.start(); int scanned = 0; int rendered = 0;
        QDirIterator files(root, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (files.hasNext() && scanned++ < 2000 && rendered < 32 && elapsed.elapsed() < 30000 && !QCoreApplication::closingDown()) {
            const QString file = files.next(); const QFileInfo info = files.fileInfo(); const QString suffix = info.suffix().toLower();
            if (!info.isFile() || info.isSymLink() || info.size() > MaxSource || (suffix != QStringLiteral("md") && suffix != QStringLiteral("markdown"))) continue;
            ++rendered;
            try { const auto result = ::render(QString::fromUtf8(readFile(file, MaxSource)), info.absolutePath(), {}); if (!result.error.isEmpty()) qWarning().noquote() << "Markdown pre-render:" << file << result.error; }
            catch (const std::exception &error) { qWarning().noquote() << "Markdown pre-render:" << file << error.what(); }
        }
        workerSlots().release(); active.store(false);
    });
    Q_UNUSED(future);
}
