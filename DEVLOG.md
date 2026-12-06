# Development log

## 2026-12-06 — Environment and implementation

- Native stack probe: CMake 4.5.1, GCC 16.2.1, Qt 6.12.1 Widgets, Qt PDF/PDFWidgets 6.14.0 and SVG/XML/SQL/concurrent, libmpv 2.6.0, libzip 1.11.4, ffmpeg, XeLaTeX 3.141592653, `pdftoppm`, Noto CJK fonts. `pkg-config` flags confirm Qt, libmpv and libzip link. No sudo.
- PySide6 / PyMuPDF downloads repeatedly stalled on PyPI wheels (81 MiB / 66 MiB dependencies) after network timeouts (130s then 360s). Switched to local C++20/Qt stack; no PyPI implementation dependency remains.
- Generated `tests/fixtures` using `python3 tests/generate_fixtures.py`: native three-page CJK TOC PDF; Markdown containing Chinese/table/code/inline and display math/real relative PNG; two-sheet JSON ZIP XMind with metadata + attachment; real RGB PNG; 3-second MP4 with MPEG4 video + AAC audio. Verified with `file`, `pdfinfo` (3 pages), `ffprobe` (video + audio, 3s) and `unzip -t`.
- CMake configure + native application + test binary linked successfully: `cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build -j2`.
- One initial launch used wrong QTest CLI syntax (fixture paths treated as test names); corrected to exact test-function or whole-suite invocation.
- Qt PDF viewer first smoke exposed a constructor-order null QScrollArea SIGSEGV. Moved widget construction before attaching the continuous widget. Verified `QT_QPA_PLATFORM=offscreen ./build/workbench-tests pdfLoadsAndPersistsPage`: 3 passed, 0 failed.
- XMind round-trip initially failed only after an earlier test had already modified the shared fixture. Regenerated it (`python3 tests/generate_fixtures.py`) before isolated testing. ZIP writer uses `QList<QByteArray>` to retain source buffers until libzip closes. `QT_QPA_PLATFORM=offscreen ./build/workbench-tests xmindRoundTripAndExports`: 3 passed, 0 failed. Backup and export outputs inspected by test.
- Verified `QT_QPA_PLATFORM=offscreen ./build/workbench-tests videoLibmpvDecodesAndPersists`: 3 passed, 0 failed, real fixture opened by libmpv.
- Native Markdown preview now invokes XeLaTeX + `pdftoppm` for actual CJK/TeX formula images; PDF export invokes XeLaTeX and embeds local PNG assets. Generator test includes inline math, display math, tables, CJK and code. Fixed table rows to run through `longtable` after the first export caught a real TeX `Misplaced alignment tab` failure.
- Exact Markdown XeLaTeX acceptance: `QT_QPA_PLATFORM=offscreen ./build/workbench-tests markdownNativeEditorAndExport` — 3 passed, 0 failed. It verifies HTML/source and nonempty actual XeLaTeX PDF export.
- At last complete suite run (before final TeX iteration), `QT_QPA_PLATFORM=offscreen ./build/workbench-tests` — 9 passed, 0 failed, 298ms. Rerun full suite after last iteration.
- `QT_QPA_PLATFORM=offscreen timeout 6s ./build/study-workbench tests/fixtures` stayed open through six-second window and exited on expected timeout; no startup errors logged. The build links no `WebEngine`, `WebView`, WebKit, CEF or Electron (`ldd build/study-workbench | grep -Ei 'WebEngine|WebView|webkit|cef|electron'` no matches).
- Git initialized on `master`; no commits created yet. Requirement's per-checkbox commit discipline still remains. No AI feature is complete until checked only after its named command passed.

## Verified fixture expansion

- `python3 tests/generate_fixtures.py && pdfinfo tests/fixtures/sample.pdf | grep Pages && unzip -t tests/fixtures/legacy.xmind` passed: 3 PDF pages; legacy ZIP all entries valid. PDF TeX compiled twice for populated TOC. JSON fixtures cover real direct ZEN topics and wrapped-exporter compatibility; XML fixture contains notes/styles/relationship and ZIP comment for preservation tests. Existing tests now use temporary copies rather than modify fixtures. Remaining module acceptance reopened because earlier tests did not prove all requested behaviors.

## Native core acceptance

- `QT_QPA_PLATFORM=offscreen ./build/workbench-tests stateStoreRoundTrip atomicWriteReplaces generatedFixturesAreReal` passed: **5 passed, 0 failed**. Proves persisted Chinese scalar, page integer, collision-prone map key, file arrays and media map across database reopen; atomic file replacement/error reporting; actual PDF text+TOC, PNG dimensions, direct/legacy ZIP entries, real video+audio duration. `StateStore` now uses a collision-free universal JSON envelope. Build targets share one native static library.

## Native workspace acceptance

- `QT_QPA_PLATFORM=offscreen ./build/workbench-tests xmindRoundTripAndExports xmindLegacyAndConcurrentSave mainWindowWorkspaceSplitAndSessionRestore`: **5 passed, 0 failed**. Workspace test opens PDF left/Markdown right, shows actual window, filters real native search results, closes normally, reopens both pane file/selection states from SQLite without manual state injection. Search uses asynchronous recursive filename indexing without symlink recursion. Viewers are explicitly deleted before their StateStore. Earlier search test accidentally found the PDF outline QTreeView; stable `workspaceTree`/`workspaceSearch` names fix the test surface, not the behavior.
- Integration compiler errors fixed against installed APIs: explicit QJsonValue instead of QJsonValueRef; qualify free `::render` to avoid QWidget::render overload; construct QDomDocument::ParseOptions flags explicitly; use QDomElement nextSiblingElement; initialize libzip error integer. XMind test found QTemporaryFile reopened the old inode after libzip replaced its pathname; reread output through a fresh QFile pathname, preserving replacement bytes.

## PDF acceptance

- `QT_QPA_PLATFORM=offscreen ./build/workbench-tests pdfLoadsAndPersistsPage`: **3 passed, 0 failed**. Actual worker-rendered page cache becomes nonempty; continuous mode and fit-width render without recursion, TOC jumps to page 1, native full-text search finds page 3, raster cache stays ≤48 MiB/3 adjacent pages, previous page restores across viewer destruction. Source PDF contains real searchable CJK and populated TOC. Search highlights use native QPdfLink rectangles painted into QPixmap copies; isolated workers never touch GUI widgets.

## Markdown editor/cache acceptance

- `cmake --build build -j2 && QT_QPA_PLATFORM=offscreen ./build/workbench-tests markdownNativeEditorAndExport`: build clean; **3 passed, 0 failed**, 6460ms. Tests await actual background publication, inspect native QTextDocument tables and ≥3 decoded TeX formula image resources, edit/save/undo/redo, observe a disk-cache hit, modify image pixels and await dependency invalidation yielding different self-contained HTML. Original source fixtures remain unchanged. Native Pandoc JSON AST parses GFM; XeLaTeX+pdftoppm produce actual math; native QTextBrowser explicitly decodes data-image resources. Background workers bounded, stale generations cancelled; no GUI update from workers.

## XMind editing/safety acceptance

- `QT_QPA_PLATFORM=offscreen ./build/workbench-tests xmindRoundTripAndExports xmindLegacyAndConcurrentSave` passed in combined module run; JSON newly added node reopens, second `.bak` exactly equals prior archive, original metadata/resources unchanged, legacy notes/style/relationships and changed title survive, concurrent external modification refuses save without touching bytes.
- `cmake --build build -j2 && QT_QPA_PLATFORM=offscreen ./build/workbench-tests xmindNativeEditingShortcutsAndDrag`: **3 passed, 0 failed**, 86ms. Actual native view Tab adds child, text item edit updates model/dirty, Enter commits, Space folds/unfolds real scene items, pointer press/move/release reparents a grandchild to another branch, Delete removes new node, safe save/reopen validates final hierarchy. Updated deprecated QMouseEvent constructor after this proof.

## Video acceptance

- `QT_QPA_PLATFORM=offscreen ./build/workbench-tests videoLibmpvDecodesAndPersists`: **3 passed, 0 failed**, 544ms. Real libmpv opens MPEG4/AAC fixture, decodes 320-pixel video, reports >2.9s duration, resumes at stored .5s, keeps pitch-correction enabled, advances playback, changes volume to 62/speed to 1.5, closes then reopens at saved timeline/controls. Offscreen uses actual decoder with null presentation, not a fake player. Production embeds `wid` before mpv initialization under Qt xcb/XWayland and chooses hardware `auto-safe`; native GPU presentation proof is separate from this test. Left/Right ±5s, Shift+Left/Right ±10s, Space pause, volume and 0.5–3× controls wired to libmpv. Progress writes throttled to two seconds plus shutdown.

## Markdown export acceptance

- `markdownNativeEditorAndExport` passing checks actual `%PDF-`, searchable Chinese + edited title, `pdffonts` Noto CJK embedding, `pdfimages -list` 640-pixel local image, HTML native GFM table with self-contained image bytes (no temp-file references), exact source export. Preview/external HTML reuse same sanitized Pandoc AST.
- `cmake --build build -j2 && QT_QPA_PLATFORM=offscreen ./build/workbench-tests markdownPaginationAndUnsafeFormula`: **3 passed, 0 failed**, 2804ms. Generates real >3-page CJK/math PDF, confirms final paragraph 169 on final page, rejects `\\input{/etc/passwd}` math with explicit unsafe error and no output file. TeX shell escape disabled; no browser/HTTP renderer.

## XMind export acceptance

- `cmake --build build -j2 && QT_QPA_PLATFORM=offscreen ./build/workbench-tests xmindRoundTripAndExports`: **3 passed, 0 failed**, 182ms. SVG is valid XML with native text/path objects, PNG signature and dimensions are decoded, PDF is one-page vector output with Chinese root text verified by independent Poppler `pdftotext` and no raster image objects (`pdfimages -list`), outline contains edited/additional nodes. Exporting PDF does not alter sibling SVG. Qt PDFium text extraction inserts `?`/line breaks between Qt-painted CJK glyphs in this distro; Poppler independently extracts complete Chinese, so verification uses correct independent decoder rather than weakening text checks.

## Final native surface and release acceptance

- Visual inspection (not just tests) found XMind fitting before visible layout reduced it to a dot, and the distro QFileSystemModel returned an empty loaded directory. Fixed map fit on native show/layout and added Fit button. Replaced opaque lazy filesystem loading with a native QStandardItem tree populated by a background recursive scan plus QFileSystemWatcher; no file mutations/symlink recursion. Tests now assert visible native tree rows before and after filtering and usable initial map scale. Split Markdown outline no longer consumes half a narrow pane; source/preview balanced with functional Outline/Preview controls. PDF controls use two native rows instead of clipped buttons.
- `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j2 && ctest --test-dir build --output-on-failure`: **clean compile, 2/2 CTest targets passed, 100%, 10.17s**. QtTest full target reports **13 passed, 0 failed, 0 skipped**. No compiler warnings. CMake's optional WrapVulkanHeaders absence is informational, not a missing required dependency; Qt Widgets/libmpv path builds without it.
- `QT_QPA_PLATFORM=offscreen XDG_CONFIG_HOME=<isolated>/config XDG_CACHE_HOME=<isolated>/cache XDG_DATA_HOME=<isolated>/data ./build/study-workbench --smoke tests/fixtures --screenshot /tmp/study-workbench-final.png`: **exit 0**. Real main window opens all four formats, creates dual panes, switches visible tabs to PDF/Markdown, exports Markdown PDF+HTML and XMind PDF/SVG/PNG/outline, checks `/proc/self/maps` for forbidden browser libraries, captures rendered native UI, closes normally. Qt offscreen emits expected platform capability messages (propagateSizeHints/raise), not application errors. Screenshot inspected: populated file tree, real CJK PDF, syntax source, tables/code and actual TeX images.
- `QT_QPA_PLATFORM=xcb ... ./build/study-workbench --smoke tests/fixtures --screenshot ...` also **exit 0** on real display. Compositor-level screen capture returned black, while QWidget capture omits foreign libmpv video child. Therefore GPU pixel presentation remains a stated visual verification limit; actual libmpv decoding, frames/duration, pitch, seek/control and resume verified independently. No fake screen modifications used.
- Final `ldd build/study-workbench | grep -E 'libQt6(WebEngine|WebView)|libwebkit|libcef|libelectron'`: **no matches**; source and CMake contain no forbidden browser dependencies. Earlier broad `cef` grep accidentally matched a hex address; final audit matches actual library names. Smoke additionally checks actual loaded process mappings.
- README includes build/run requirements, native stack, shortcuts, cache limits, backups, tested functionality and compositor limitation. Each verified disk checklist item is committed separately through selective session commits; final cleanup/docs follow the same path.
