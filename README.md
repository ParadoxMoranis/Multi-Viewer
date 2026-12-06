# 研习 · Native Study Workbench

纯原生、本地优先的考研复习工作台。**C++20 + Qt Widgets**；PDFium、libmpv、Pandoc/XeLaTeX、QGraphicsScene 分别负责 PDF、视频、Markdown/公式与思维导图。没有 WebView、浏览器进程、本地 HTTP Server 或在线服务。直接打开已有复习目录，不复制或重排原文件。

## 构建与运行

已验证 Linux / Qt 6.12.1、Qt PDF 6.140.0、GCC 16、libmpv 2.6、libzip 1.11、Pandoc 3.11。

必需：CMake ≥3.25、C++20 编译器、pkg-config、Qt 6 ≥6.8 的 Widgets/Pdf/PdfWidgets/Svg/Xml/Sql/Concurrent/Test、SQLite Qt 插件、libmpv、libzip、Pandoc、XeLaTeX、Poppler 工具 `pdftoppm/pdftotext/pdffonts/pdfimages`、Noto Serif/Sans CJK SC 字体。TeX 需 `ctex`、`fontspec`、`xeCJK`、`standalone`、`amsmath/amssymb`、`xcolor`、`cancel`、`fancyvrb/fvextra`、`longtable/booktabs`、`unicode-math`、`hyperref` 等 Pandoc 默认模板依赖。测试视频生成需 ffmpeg；生成器仅使用 Python 标准库。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
./build/study-workbench /path/to/复习资料

# 已提交真实 fixtures；只有想重新生成时才需要运行：
python3 tests/generate_fixtures.py

# 不修改 fixtures，不需要显示器
ctest --test-dir build --output-on-failure

# 真正运行主窗口、打开四种格式、切标签/双栏、导出后正常退出
QT_QPA_PLATFORM=offscreen ./build/study-workbench \
  --smoke tests/fixtures --screenshot /tmp/study-workbench.png
```

Linux 视频嵌入使用 `wid` 原生窗口句柄；有 DISPLAY 时应用默认选择 `xcb`，Wayland 桌面通过 XWayland 运行。显式纯 Wayland 插件不能把 Wayland 对象当 X11 窗口，视频会给出明确错误；可用 `QT_QPA_PLATFORM=xcb` 启动。无头验证使用真实 libmpv 解码加 `vo=null/ao=null`，不是假播放器；不声称无头测试证明 GPU 屏幕呈现。

## 使用

- **File → Open directory… / 打开目录**：打开已有资料文件夹。目录树藏在右侧圆角抽屉，光标靠近右边缘自动展开，离开约550ms收起；固定按钮保持展开，`Ctrl+P` 展开并搜索。双击资料总是新建标签，不替换当前内容。只显示支持的文档和视频，不显示 txt/图片/备份等辅助文件。
- **大目录限制**：根目录算第0层，最多扫描到第5层（不进入第6层），不沿符号链接递归。每个目录直属可播放/展示文件最多200个；发现第201个时整条该目录分支拒绝载入并显示原因，不悄悄截取前200个。其他正常分支仍可浏览；可通过 File 单独打开更深或更小目录。Markdown 后台预热遵守相同限制。
- **界面**：参考 [Moranis 博客](https://moranis.blog/) 的 hue-210 冷蓝配色、白/深蓝灰卡片、圆角、留白；完全由 Qt 控件绘制，不下载网页背景或运行网页界面。
- **PDF**：异步分页位图、相邻页缓存 ≤48 MiB、单页/连续、比例/适宽、目录、搜索/上下一处及原生高亮；记忆页码。大 PDF 不会预先栅格化所有页。
- **Markdown**：源码高亮、行号、标题大纲、原生实时预览；GFM 表格/任务/高亮代码、本地图片、真正 XeLaTeX 数学图像。Outline/Preview 按钮控制布局；双栏中默认隐藏标题侧栏以保留编辑宽度。后台增量 AST/公式/依赖缓存，修改图片后失效；工作区后台预热。
- **XMind**：ZEN/2020+ ZIP JSON（直接/包装 topic）和 XMind 8 XML，多 sheet、自动矢量树、双击/F2 改文字、折叠、缩放拖动、拖到其他节点改父子关系（拒绝环）。Fit 适应实际可见画布。保存前 `.bak` 是上一次磁盘内容，原子替换原文件；保留未知 JSON/XML、ZIP 元信息、样式和附件，拒绝覆盖外部并发修改。
- **视频**：libmpv/FFmpeg 多格式解码，MP4/MKV/FLV 已实际验证；音量/静音、−100…100亮度、0.5–3×不变调倍速、精确时间轴点击/拖动、5/10秒快进退、开头/结尾定位、全屏和重置。音量/静音/亮度/速度/断点自动记忆。解码下拉选择自动安全 `auto-safe`、自动复制 `auto-copy` 或软件 `no`，下方显示真实 hwdec/codec/分辨率。硬件不可用时透明回退软件，不伪称所有机器都使用GPU。

## 导出

| 文档 | 格式与实现 |
| --- | --- |
| Markdown | XeLaTeX PDF：中文字体嵌入、数学、代码、本地图片及分页；自包含 HTML 内嵌图片/公式；原始 `.md` |
| XMind 当前 sheet | 直接 QPainter 矢量 PDF/SVG；高清 PNG；Markdown 层级大纲 |

HTML 只是导出文件，应用从不使用浏览器显示。数学采用安全数学命令集，原始可执行 TeX/危险命令被拒绝；不会用纯文本假装公式已排版。错误会显示状态/原生弹窗并记录日志。

## 状态、资源与安全

- 状态：`QStandardPaths::AppConfigLocation/state.sqlite3`，通常在 `$XDG_CONFIG_HOME/Local Study Tools/NativeStudyWorkbench/`；保存工作区、各栏标签/选择、宽度、主题、PDF 页码、视频进度/音量/速度。
- 预渲染缓存：`QStandardPaths::CacheLocation/markdown-pandoc-v5`，内容/资源哈希、最大约192 MiB/512项；渲染工作线程数2，最多4个已接纳任务。交互文档源16 MiB、单图24 MiB/3200万像素、输出64 MiB的资源保护会明确报错，不静默假渲染。
- 日志：`QStandardPaths::AppLocalDataLocation/workbench.log`。不自动保存编辑内容；关闭脏文档询问保存/丢弃/取消。原目录只在用户保存或指定导出时写入。
- XMind 渲染保留文件样式数据，但使用统一清晰的原生逻辑树布局，不宣称逐像素复刻所有商业 XMind 布局、附件编辑器或主题效果。
- Qt PDF 是 standalone PDFium；发行版可能把它放在 QtWebEngine 源码包，但程序不链接/加载 WebEngineCore/WebView。`--smoke` 在 Linux 检查真实 `/proc/self/maps`。

## 快捷键

| 按键 | 动作 |
| --- | --- |
| Ctrl+O / Ctrl+Shift+O | 打开文件 / 目录 |
| Ctrl+S / Ctrl+W | 保存当前焦点栏文档 / 关闭标签 |
| Ctrl+\\ | 左右分屏 |
| Ctrl+Shift+M | 当前标签移到另一栏 |
| Ctrl+Shift+E / Ctrl+Shift+T | 导出 / 明暗主题 |
| Ctrl+P | 展开右侧目录并搜索 |
| PDF Left / Right | 前/后一页 |
| 视频 Space / K；M；Up / Down | 播放暂停；静音；音量 ±5% |
| 视频 Left / Right；Shift+Left / Right 或 J / L | 精确 ±5秒；±10秒 |
| 视频 Home / End | 开头 / 结尾 |
| 视频 + / − 或 . / , | 倍速 ±0.25×，范围0.5–3× |
| 视频 B / Shift+B；R | 亮度 ±5；重置音量/亮度/静音/速度 |
| 视频 F / Escape | 全屏 / 退出全屏；视频面板含快捷键帮助 |
| XMind Tab / Enter / Delete / Space | 子节点 / 同级 / 删除 / 折叠展开 |
| XMind F2 或双击；滚轮；拖空白或中键 | 编辑；锚点缩放；平移 |

## 验证证据

`DEVLOG.md` 记录每个验收命令、真实失败与修复。QtTest 覆盖 SQLite 重开、原子写、真实 fixtures、PDF 异步缓存/搜索/连续/记忆、Markdown 原生公式资源/依赖缓存/长文 PDF 分页/CJK嵌入/注入拒绝、XMind JSON/XML元信息/备份/并发保护/实际键鼠拖动及矢量导出、libmpv 真实解码与断点恢复、双栏与文件树重启。最终 `ctest` 与主窗口 `--smoke` 结果见日志。屏幕合成器级抓图在本环境返回黑图，因此采用原生 QWidget 绘制截图验证文档界面，不伪称其证明视频 GPU 画面。

现代播放器和目录抽屉截图可用：`QT_QPA_PLATFORM=offscreen ./build/study-workbench --smoke tests/fixtures --video-preview --screenshot /tmp/modern-player.png`。离屏视频区域为真实解码后的 null 输出黑色区域；控制与状态仍是真实 libmpv 属性。

## CI/CD 与 Release

GitHub Actions 工作流：[Native CI and Release](https://github.com/ParadoxMoranis/Multi-Viewer/actions/workflows/native-ci.yml)。`master/main` 推送和 PR 自动运行；`vX.Y.Z` tag 在同一套测试通过后自动发布 Release。发布 job 单独获得 `contents:write`，PR/构建 job 仅只读；checkout/upload/download actions 固定到已验证 commit。

CI 在 Arch Linux 容器安装与当前原生栈匹配的依赖，运行 Release 构建、完整 QtTest/CTest、四格式主窗口冒烟及无浏览器引擎审计，上传测试日志、原生截图和安装包。容器使用滚动发行版系统包，因此不宣称不同日期的编译结果逐字节相同；发布包记录准确依赖版本。

```sh
# 本机使用已安装依赖验证，不执行 sudo
bash scripts/ci/verify.sh build
# 生成原生 Linux x86_64 tar.gz 和 SHA-256
bash scripts/package-release.sh build dist
# 解压后可直接运行或安装到用户目录
tar -xzf native-study-workbench-0.1.0-linux-x86_64.tar.gz
cd native-study-workbench-0.1.0-linux-x86_64
./install-user.sh                 # 默认 ~/.local，也可传绝对前缀
```

发布包为 **Arch Linux x86_64 动态链接包**，包含原生程序、图标、桌面入口、用户安装脚本、运行依赖及构建版本清单；不捆绑 Qt/TeX/编解码器，不冒充 AppImage。其他发行版建议从源码编译。校验用 `sha256sum -c *.sha256`。对相同构建与 `SOURCE_DATE_EPOCH`，打包排序/时间戳/所有者及清单已规范化，可重复生成同一压缩包。

维护者发布步骤：先更新 `CMakeLists.txt` 的版本并提交，推送对应 `vX.Y.Z` tag；工作流校验 tag 和工程版本一致，测试失败不会发布。仓库当前保持私有，Release 也仅授权用户可见。

首次发布：[v0.1.0 下载](https://github.com/ParadoxMoranis/Multi-Viewer/releases/tag/v0.1.0)；[通过的完整发布流水线](https://github.com/ParadoxMoranis/Multi-Viewer/actions/runs/47634723194)。已下载云端实际附件并通过 SHA-256 校验。
