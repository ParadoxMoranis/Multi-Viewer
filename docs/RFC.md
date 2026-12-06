# Native Study Workbench RFC

## Environment and final decision

Linux x86_64 provides CMake 4.5.1, GCC 16.2.1, Qt 6.12.1 Widgets/SVG/XML/SQL/Concurrent/Test, standalone Qt PDF/PDFium 6.140.0, libmpv 2.6.0, libzip 1.11.4, ffmpeg, Pandoc 3.11, XeLaTeX, Poppler utilities, Noto/Source Han CJK fonts. Two Python wheel downloads exceeded network deadlines; the final stack is **C++20 + system Qt Widgets**. All required headers and link libraries are locally verified without sudo. CMake detects executables and imported libraries. No Python runtime dependency; Python standard library generates test fixtures only.

Qt PDF links standalone PDFium, not Qt WebEngineCore or Chromium browser surfaces. The distro ships Qt PDF in a QtWebEngine source/package family, but the executable must not load `libQt6WebEngine*`, `libQt6WebView*`, WebKit, CEF or any browser process. Audit runtime `ldd` and loaded mappings, not unrelated globally installed packages.

Markdown parsing uses the installed **Pandoc CLI** (GFM JSON AST), not a custom regex parser. Qt QTextDocument renders native rich-text tables/tasks/code/local images; math uses XeLaTeX-rendered native images. XeLaTeX creates paginated vector PDFs with embedded Noto CJK, code and local images. Compiler subprocesses disable shell escape; raw HTML/TeX metadata and unsafe math commands are rejected/sanitized before compilation. HTML export is a self-contained artifact, never displayed through a browser widget. Background workers parse/render and write content/asset-addressed disk caches; generation IDs prevent old edits replacing new preview. Workspace warmup runs on a bounded native worker pool without touching widgets.

XMind ZIP save copies the original archive then replaces only content.json/content.xml, retaining ZIP comments, entries/styles/assets and unknown JSON/XML fields. Legacy XML stays XML and preserves original DOM. Every successful edit save refreshes `.bak` to exact previous bytes and atomically replaces the main file. Concurrent external modifications refuse overwrite. Native QGraphicsScene handles text/layout/drag reparent/collapse. Export paints scene directly to PDF/SVG/PNG.

Linux libmpv `wid` embedding selects X11/XWayland (`xcb`) when DISPLAY exists; it never sends a Wayland object pointer as an X11 window. Offscreen tests use real libmpv decoding with `vo=null,ao=null`; they assert decoded 320-pixel video parameters and timeline advance, not merely successful construction. Production uses hardware `auto-safe`, pitch correction, volume/resume and pause. Pure-Wayland embedding without XWayland is not supported by the wid path and must report an explicit error rather than show a fake surface.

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

## State and shutdown ownership

StateStore wraps every JSON value in a uniform `{value: ...}` envelope, preserving scalars, arrays and maps without key collisions. MainWindow stores one `window` record with workspace, theme, horizontal splitter sizes, active pane and each pane's files/selected index. Restore is guarded against transient writes. All SQLite writes occur on GUI thread. Viewers finish workers/media and are destroyed before the StateStore; close prompts are a separate validation pass before any viewer shutdown.

## Licensing and portability

Qt uses its available LGPL/GPL/commercial terms; PDFium and libmpv/FFmpeg/Pandoc/TeX retain their respective upstream licenses. This repository does not relicense dependencies or claim a self-contained distributable. The verified build target is this Linux desktop with X11/XWayland; installers and Windows/macOS ports are outside the requested local build.
