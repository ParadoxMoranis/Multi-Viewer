# 研习 · Native Study Workbench

[![Native CI](https://github.com/ParadoxMoranis/Multi-Viewer/actions/workflows/native-ci.yml/badge.svg)](https://github.com/ParadoxMoranis/Multi-Viewer/actions/workflows/native-ci.yml)

把本地 PDF、网课视频、Markdown 笔记和 XMind 思维导图放进同一个原生复习工作台。直接打开已有文件夹、左右分屏；资料留在本地。

**C++20 · Qt Widgets · 不使用 WebView**

[Release 下载](https://github.com/ParadoxMoranis/Multi-Viewer/releases) · [安装说明](#安装) · [源码构建](#源码构建) · [CI 验收](https://github.com/ParadoxMoranis/Multi-Viewer/actions)

## 下载

| 平台 | 架构 | 发布包 |
| --- | --- | --- |
| Windows 10/11 | x86_64 | [v0.2.0 ZIP](https://github.com/ParadoxMoranis/Multi-Viewer/releases/tag/v0.2.0)；解压启动和四格式验收通过 |
| macOS 15 | Apple Silicon / arm64 | [v0.2.0 ZIP](https://github.com/ParadoxMoranis/Multi-Viewer/releases/tag/v0.2.0)；`.app` 解压启动和四格式验证已通过 |
| Arch Linux | x86_64 | [v0.2.0 动态链接 tar.gz](https://github.com/ParadoxMoranis/Multi-Viewer/releases/tag/v0.2.0) |

Windows、macOS、Linux 均已通过原生构建、完整测试、平台冒烟与安装包解压/启动验收；v0.2.0 已发布。[候选验收](https://github.com/ParadoxMoranis/Multi-Viewer/actions/runs/47662131979)和[正式发布流水线](https://github.com/ParadoxMoranis/Multi-Viewer/actions/runs/47663304749)均通过。Windows 曾在较早一次 CI 中报告长文 PDF `Access is denied`，最终两轮完整验收未复现；根因尚未确认，记录保留在 [DEVLOG](DEVLOG.md)。Windows ARM64、Intel Mac 与其他 Linux 发行版不在当前二进制验收范围内。

**Markdown → PDF 需要 Pandoc、XeLaTeX、Poppler 与中文字体。** Windows/macOS 提供依赖安装脚本；完整 TeX 工具链很大，不伪装成轻量便携包。首次安装依赖需要联网和数 GB 磁盘空间。日常文档操作在本地进行，应用不上传文件或启动本地 Web 服务。

## 安装

安装时请只运行与你实际下载的 Release 附件相对应的步骤。

### Windows

1. 安装 [MSYS2](https://www.msys2.org/)，使用 UCRT64 环境完成首次更新。
2. 在解压目录运行 PowerShell：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\setup-dependencies.ps1
```

首次安装会下载 Pandoc、XeLaTeX、Poppler 与 Noto CJK 字体。之后打开 `launch.cmd`，或指定资料文件夹：

```cmd
launch.cmd "D:\Study\考研资料"
```

非默认 MSYS2 安装位置可对安装脚本传入 `-MsysRoot D:\msys64`，并在启动时设置 `WORKBENCH_MSYS2_ROOT`。依赖详情见 [WINDOWS.txt](packaging/WINDOWS.txt)。

包未由商业证书签名。打开前可使用随包 SHA-256 校验核对完整性。

### macOS

支持 Apple Silicon、macOS 15。解压后将 `study-workbench.app` 移到所需位置。使用 Markdown 前，安装 [Homebrew](https://brew.sh/) 并在解压目录运行：

```sh
bash install-dependencies.sh --runtime-only
```

安装完成后打开 `.app`。应用为 ad-hoc 签名，**未使用 Developer ID 签名或 notarize**；首次启动时按 macOS“隐私与安全性”提示批准此应用。无需关闭 Gatekeeper。更多细节见 [MACOS.txt](packaging/MACOS.txt)。

### Arch Linux

安装 [RUNTIME.txt](packaging/RUNTIME.txt) 列出的运行库，解压后运行：

```sh
./bin/study-workbench /path/to/考研资料
# 可选：安装到用户目录，无需 sudo
./install-user.sh
```

视频嵌入需要 X11/XWayland。Wayland 会话如视频窗口无法嵌入，可运行 `QT_QPA_PLATFORM=xcb`。其他 Linux 发行版可自行用系统 Qt/libmpv 编译。

### 校验下载

```sh
# Linux
sha256sum -c 文件.tar.gz.sha256
# macOS
shasum -a 256 -c 文件.zip.sha256
```

Windows 使用 `Get-FileHash 文件.zip -Algorithm SHA256`，对照对应 `.sha256` 文件内容。

## 开始使用

1. **File → Open directory…** 打开已有本地复习资料夹。
2. 光标靠近窗口右边缘，打开文件抽屉；离开约 550 ms 后自动收起。固定按钮保持展开，`Ctrl+P` 展开并搜索目录。
3. 双击文件，在当前栏新建标签；打开双栏后即可一边看 PDF/视频，一边记 Markdown 或编辑 XMind。

文件索引根目录为深度 0，扫描到深度 5，不沿符号链接递归。每个目录直接包含的可查看文档和视频最多 200 个；发现第 201 个时，整条分支会提示并拒绝载入。其他有效目录仍可浏览；更深的文件夹可以单独打开。

## 功能

- **PDF**：异步分页与有界位图缓存、适合宽度、缩放、单页/连续滚动、目录、全文检索/高亮、上次页码恢复。
- **视频**：原生 libmpv/FFmpeg 解码，已验证 MP4/MKV/FLV；硬件自动/自动复制/软件解码选择，实际解码器信息、断点/音量记忆、静音、亮度、时间轴拖动、快进退、全屏、0.5–3 倍不变调播放。硬件支持依显卡与编解码格式而异，自动模式不保证总是硬件解码。
- **Markdown**：原生源码高亮、行号、标题大纲、GFM 表格/任务列表/代码块、本地图片、原生预览、真正 XeLaTeX 数学排版。后台增量 AST/公式与资源缓存。可导出嵌入中文字体/公式/代码/图片并分页的 PDF、自包含 HTML 或源码。
- **XMind**：支持新格式 ZIP+JSON 与旧格式 XML；多 Sheet、原生矢量树布局、文本编辑、加删/折叠节点与拖拽换父级；`.bak`、原子替换、外部变更保护。可导出 PDF/SVG/PNG 和 Markdown 大纲。
- **工作区**：原生多标签、左右双栏、标签移栏、暗/亮主题与会话恢复。蓝色配色和圆角卡片参考 [Moranis](https://moranis.blog/)，使用本地 Qt 控件绘制。

XMind 编辑尽可能保留源 ZIP 里的元数据、未知字段、样式与附件；画布采用统一逻辑树，不承诺逐像素复刻商业 XMind 的所有主题、布局和附件编辑功能。

## 快捷键

| 按键 | 动作 |
| --- | --- |
| `Ctrl+O` / `Ctrl+Shift+O` | 打开文件 / 文件夹 |
| `Ctrl+S` / `Ctrl+W` | 保存当前文档 / 关闭当前栏标签 |
| `Ctrl+\\` / `Ctrl+Shift+M` | 开关双栏 / 将标签移到另一栏 |
| `Ctrl+P` / `Ctrl+Shift+E` / `Ctrl+Shift+T` | 搜索目录 / 导出 / 切换主题 |
| PDF `←` / `→` | 前后翻页 |
| 视频 `Space` 或 `K` / `M` | 播放暂停 / 静音 |
| 视频 `↑` / `↓` | 音量 ±5% |
| 视频 `←` / `→`；`Shift+←` / `Shift+→` 或 `J` / `L` | ±5 秒 / ±10 秒 |
| 视频 `Home` / `End`，`F` / `Esc` | 开头/结尾；全屏/退出 |
| 视频 `+` / `−` 或 `.` / `,` | 倍速 ±0.25 倍 |
| 视频 `B` / `Shift+B`，`R` | 亮度 ±5；重置播放设置 |
| XMind `Tab` / `Enter` / `Delete` / `Space` | 子节点 / 同级 / 删除 / 折叠 |
| XMind `F2` / 双击；滚轮；空白拖动/中键 | 编辑文字；缩放；平移 |

## 源码构建

要求 CMake ≥3.25、C++20 编译器、Qt ≥6.8（Widgets、Pdf、PdfWidgets、Svg、Xml、Sql、Concurrent、Test、OpenGLWidgets）、libmpv 与 libzip；完整 Markdown 导出还需要 Pandoc、XeLaTeX、Poppler 与中文字体。各平台安装命令以仓库中的可执行 CI 脚本为准。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

- **Linux/Arch**：依赖清单和安装命令见 `scripts/ci/install-arch-dependencies.sh`；脚本用于临时 CI 容器。本机构建无需照抄其 root 包管理操作。
- **Windows/UCRT64**：使用 MSYS2 UCRT64，依赖脚本为 `scripts/ci/install-windows-dependencies.ps1`。
- **macOS arm64**：运行 `scripts/ci/install-macos-dependencies.sh`，配置时指定 `-DCMAKE_PREFIX_PATH="$HOME/Qt/6.8.3/macos" -DCMAKE_OSX_ARCHITECTURES=arm64`。

主窗口四格式离屏冒烟和真实文档导出：

```sh
QT_QPA_PLATFORM=offscreen ./build/study-workbench \
  --smoke tests/fixtures --video-preview --screenshot /tmp/study-workbench.png
```

离屏 mpv 验收使用真实 FFmpeg 解码、空音频/视频输出；它验证的是解码与控件逻辑，不是显卡的真实屏幕呈现。macOS 会额外在真实 GUI 中检查 libmpv OpenGL 帧呈现。

## CI 与发布

[Native CI and Release](https://github.com/ParadoxMoranis/Multi-Viewer/actions/workflows/native-ci.yml) 在 Arch Linux、Windows UCRT64 与 macOS arm64 上分别进行构建、测试及四格式 GUI/文档验收。发布工作流只在三个平台全部通过后，才对版本匹配的 `vX.Y.Z` tag 发布平台包和 SHA-256 文件。

应用以原生 Qt Widgets 绘制，不链接 WebEngine/WebView、Chromium、WebKit 或 CEF；不包含 HTTP 服务，也无浏览器回退。Markdown HTML 仅作为导出文件。TeX shell escape 关闭，公式接受安全命令集。

真实依赖、架构决策和数据格式详见 [RFC](docs/RFC.md)；带命令与实际验收结果的开发记录详见 [DEVLOG](DEVLOG.md)。Windows 与 macOS 包没有商业签名/notarize；TeX 字体安装与下载的限制如上。平台支持和 Release 链接只在对应 GitHub 作业真实通过后更新。

## 目录结构

```text
src/                   原生 Qt 界面和 PDF/Markdown/XMind/视频模块
scripts/ci/             多平台依赖安装、构建和验收
scripts/package-*.sh    平台打包和动态库检查
packaging/              平台运行说明与桌面元信息
tests/                  原生回归测试和真实小型 fixtures
docs/RFC.md             技术决策与原生模块接口
TASKS.md / DEVLOG.md    任务记录与实际验收证据
```

不提交用户资料、缓存、日志、IDE 状态或本地构建产物。测试用的少量真实文档 fixtures 保存在版本库。