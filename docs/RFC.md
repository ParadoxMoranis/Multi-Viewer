# Native Study Workbench RFC

## Environment and final decision

Linux x86_64 provides CMake, GCC/Clang, Qt 6.12.1 Widgets/PDF/SVG/XML, libmpv 2.6.0, ffmpeg, XeLaTeX and CJK Noto/Source Han fonts. Python 3.12 is installed via uv, but fetching PySide6 (~81 MiB), PyMuPDF (~66 MiB), and transitive wheels exceeded repeated 300/360-second network deadlines. Two unsuccessful package-download attempts are recorded in DEVLOG. Do not depend on network or sudo. Use **C++20 + system Qt 6 native widgets**, Qt PDF (PDFium) and Qt SVG/Xml, direct libmpv C API, SQLite through Qt SQL, native Qt rich-text editor, installed XeLaTeX + dvipng/dvisvgm for real formula/PDF output, and a ZIP reader/writer validated locally before adoption. No browser engine, WebView, renderer process, or local server.

Use stable imported direct Qt APIs and local CMake. TeX formula and PDF output is real XeLaTeX, CJK font embedded. `QTextDocument` renders common GFM tables/lists/code and relative images. Formula preprocessing emits actual native-rendered TeX formula image resources, and full PDF export invokes XeLaTeX with shell escape disabled. Unknown Markdown syntax stays visible as source rather than silently lost. XMind ZIP entries are retained byte-for-byte except edited `content.json`/`content.xml`; save backs up then atomically replaces. The available zip/unzip executables are a fallback only if a locally linkable ZIP library is unavailable.

## Interfaces

- `StateStore`: QSQLITE JSON values for window session, pane/tab selections, PDF page, video position/volume/speed.
- `DocumentViewer : QWidget`: file identity, dirty status, `save()`, `shutdown()`, `exportTo()` contract; unsupported export reports an error, never fakes success.
- `PdfViewer`: Qt PDF asynchronous page view, TOC, text search, continuous/single/zoom, persisted page.
- `MarkdownViewer`: native `QPlainTextEdit`, syntax format and line-number gutter, heading outline; native rich-text preview and genuine XeLaTeX-compiled math; asynchronous generation-guarded cache; atomic save; real PDF/HTML/source exports.
- `XMindDocument` and `XMindViewer`: modern JSON and legacy XML ZIP support, native `QGraphicsScene` layout/editing, backup+atomic write and all vector/raster/outline exports.
- `VideoViewer`: libmpv C API embedded using QWidget `winId()`, software/headless decode setting only in tests, production hardware-auto. Pitch-safe speed, input controls, persisted progress/volume.
- `MainWindow`: workspace tree/search, splitter with movable native tab panes, folder/session/theme restore, shortcut/action menu, close lifecycle and explicit error reporting.

## Verification

Verify system headers, CMake target compile/link and a small offscreen native executable before integration. Use local deterministic fixtures and Qt offscreen application/tests; process media with real installed ffmpeg/libmpv and inspect PDF/image structures. Each checklist completion requires a passing named command/result in DEVLOG and selective commit. Never claim headless capture validates on-screen hardware rendering.
