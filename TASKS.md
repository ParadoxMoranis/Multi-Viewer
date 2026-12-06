# Delivery tasks

## Phase 0
- [x] Verify native stack and dependencies; Qt Widgets/PDF/SVG/SQL + libmpv/libzip link; XeLaTeX/CJK compile verified via real three-page fixture. C++20 architecture locked in RFC.

## Phase 1
- [x] Implement SQLite state and common document lifecycle with isolated persistence tests.
- [x] Implement folder search, dual tab panes, theme, session restoration and shell smoke.
- [x] Generate actual Chinese/math/image Markdown, direct and wrapped JSON XMind, legacy XML XMind, three-page searchable PDF and three-second audio/video fixtures.

## Phase 2 — sequential module acceptance
- [x] PDF: asynchronous bounded rendering, zoom/fit, single/continuous, TOC, search and restored-page tests.
- [x] Markdown: highlighted source/line numbers/outline, full GFM/CJK/math/images, background disk-cache and invalidation tests.
- [x] XMind: JSON/XML preservation, native layout/edit/add/delete/fold/reparent, backup+atomic round-trip tests.
- [x] Video: native libmpv embedding, actual decoded frames, pitch-correct speed, seek, volume and resume tests.

## Phase 3
- [x] Markdown: XeLaTeX PDF embedded CJK/math/code/image pagination and self-contained HTML/source export tests.
- [x] XMind: vector PDF/SVG, PNG and Markdown outline signature/dimension/content validation.
- [x] Global shortcuts, visible errors/logs, README, offscreen all-format integration, native screenshot, dependency audit, final commit.

## Modernization and advanced video
- [x] Apply blog hue-210 rounded-card native design and verify actual UI.
- [x] Add advanced libmpv brightness/volume/mute/decoder/timeline/speed controls and scoped shortcut help.
- [x] Add right-edge hover/pin directory drawer; File → Open directory and double-click new tabs.
- [x] Verify root-depth-0 to depth-5 indexing and reject >200 directly viewable files per directory with visible notices.
- [x] Extend native regressions, test multiple video containers, full-suite/smoke screenshot, update README/DEVLOG and commit.

## CI/CD and release
- [x] Add native Arch Linux CI build/test/smoke/no-browser auditing with read-only build permissions.
- [x] Add deterministic release archive/checksum, desktop metadata/icon and user-local installer; validate extracted executable.
- [x] Push workflow/source and publish v0.1.0 GitHub Release; record actual hosted workflow/release results.

## Native Windows and macOS compatibility
- [x] Complete hosted Windows test, GUI and extracted package acceptance; record the transient XeLaTeX `Access is denied` observation and the two clean full-suite reruns.
- [x] Add verified Windows UCRT64 and macOS Apple Silicon dependencies, full platform suites and runnable distribution package archive acceptance.
- [x] Gate and publish v0.2.0 Windows/macOS/Linux assets after all three archive verification gates passed. Preserve the transient Windows long-document XeLaTeX `Access is denied` run and two full Windows acceptance reruns which passed 16/16.
