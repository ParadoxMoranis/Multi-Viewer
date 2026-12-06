#!/usr/bin/env python3
"""Generate inspectable local-only media and study-document fixtures."""
import json, struct, subprocess, tempfile, zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent / "fixtures"
ROOT.mkdir(parents=True, exist_ok=True)

# A nonempty, real 640x400 RGB PNG rendered without remote or optional packages.
w, h = 640, 400
raw = b"".join(b"\0" + bytes([250 if (x // 20 + y // 20) % 2 else 218 for x in range(w) for _ in range(3)]) for y in range(h))
import zlib
def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff)
png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">2I5B", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
(ROOT / "study-image.png").write_bytes(png)
(ROOT / "sample.md").write_text("""# 考研本地复习样例

这是包含**中文**和 *重点* 的本地复习材料。\n\n## 常见表格\n\n| 内容 | 结果 |\n| --- | --- |\n| 1 + 1 | 2 |\n| 极限 | 收敛 |\n\n## 算法代码\n\n```cpp\n#include <iostream>\nint main() { std::cout << \"学习\" << 42; }\n```\n\n行内公式：$E = mc^2$，并验证求和符号 $\\sum_{k=1}^{n}k = \\frac{n(n+1)}{2}$。\n\n块级积分：\n\n$$\\int_0^1 x^2\\,dx = \\frac{1}{3}$$\n\n![本地检查图](study-image.png)\n\n- [x] 离线阅读\n- [ ] 复查公式\n""", encoding="utf-8")
sheets = [
    {"id": "sheet-1", "title": "线性代数", "rootTopic": {"id": "root-1", "title": "矩阵与线性变换", "style": {"properties": [{"name": "topicLineColor", "value": "#4b86c5"}]}, "children": {"attached": [{"topic": {"id": "a-1", "title": "特征值", "children": {"attached": [{"topic": {"id": "a-1-i", "title": "特征多项式"}}, {"topic": {"id": "a-1-ii", "title": "相似对角化"}}]}}}, {"topic": {"id": "a-2", "title": "矩阵分解", "children": {"attached": [{"topic": {"id": "a-2-i", "title": "LU 分解"}}]}}}]}}},
    {"id": "sheet-2", "title": "概率论", "rootTopic": {"id": "root-2", "title": "概率与统计", "children": {"attached": [{"topic": {"id": "b-1", "title": "随机变量"}}, {"topic": {"id": "b-2", "title": "极限定理"}}]}}}
]
# XMind ZEN uses direct topic objects. Keep a wrapped variant for older exporters.
wrapped_sheets = json.loads(json.dumps(sheets))
def unwrap(node):
    attached = node.get("children", {}).get("attached", [])
    node.setdefault("children", {})["attached"] = [item.get("topic", item) for item in attached]
    for child in node["children"]["attached"]:
        unwrap(child)
for sheet in sheets:
    unwrap(sheet["rootTopic"])
with zipfile.ZipFile(ROOT / "sample.xmind", "w", zipfile.ZIP_DEFLATED) as archive:
    archive.writestr("content.json", json.dumps(sheets, ensure_ascii=False, indent=2))
    archive.writestr("metadata.json", '{"creator":"Study Workbench","version":"2.0"}')
    archive.writestr("resources/keep.txt", "preserved attachment\n")
    archive.writestr("manifest.json", json.dumps({"file-entries": {"content.json": {"media-type": "application/json"}}}))
with zipfile.ZipFile(ROOT / "wrapped.xmind", "w", zipfile.ZIP_DEFLATED) as archive:
    archive.writestr("content.json", json.dumps(wrapped_sheets, ensure_ascii=False))
legacy = '''<?xml version="1.0" encoding="UTF-8"?>
<xmap-content xmlns="urn:xmind:xmap:xmlns:content:2.0" version="2.0">
 <sheet id="legacy-sheet"><title>旧版导图</title><topic id="legacy-root" style-id="keep-style">
 <title>旧版主题</title><notes><plain>保留笔记</plain></notes><children><topics type="attached">
 <topic id="legacy-child"><title>子节点</title><markers><marker-ref marker-id="priority-1"/></markers></topic>
 </topics></children></topic><relationships><relationship id="keep-relation" end1="legacy-root" end2="legacy-child"/></relationships></sheet>
</xmap-content>'''
with zipfile.ZipFile(ROOT / "legacy.xmind", "w", zipfile.ZIP_DEFLATED) as archive:
    archive.comment = b"Preserve ZIP comment"
    archive.writestr("content.xml", legacy)
    archive.writestr("resources/attachment.txt", "legacy attachment")
    archive.writestr("styles.xml", '<styles><style id="keep-style"/></styles>')

tex = r"""\documentclass[UTF8,12pt]{ctexart}
\usepackage[a4paper,margin=25mm]{geometry}
\usepackage{hyperref}
\setCJKmainfont{Noto Serif CJK SC}
\setCJKsansfont{Noto Sans CJK SC}
\begin{document}
\tableofcontents
\section{第一章：线性代数}
矩阵 $A$ 的特征值满足特征方程 $\det(A-\lambda I)=0$。本页提供可搜索文字。\newpage
\section{第二章：概率论}
离散概率满足 $\sum_i p_i=1$。\newpage
\section{第三章：英语阅读}
Local native PDF fixture page three. 中文字体与可检索页面。
\end{document}
"""
with tempfile.TemporaryDirectory(prefix="study-fixture-") as tmp:
    tex_path = Path(tmp) / "sample.tex"
    tex_path.write_text(tex, encoding="utf-8")
    subprocess.run(["xelatex", "-halt-on-error", "-interaction=nonstopmode", "-output-directory", tmp, str(tex_path)], check=True, capture_output=True, timeout=90)
    # A second pass resolves the actual TOC and native PDF bookmarks.
    subprocess.run(["xelatex", "-no-shell-escape", "-halt-on-error", "-interaction=nonstopmode", "-output-directory", tmp, str(tex_path)], check=True, capture_output=True, timeout=90)
    (ROOT / "sample.pdf").write_bytes((Path(tmp) / "sample.pdf").read_bytes())
subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i", "testsrc=size=320x240:rate=15:duration=3", "-f", "lavfi", "-i", "sine=frequency=440:duration=3", "-shortest", "-c:v", "mpeg4", "-q:v", "5", "-c:a", "aac", "-b:a", "64k", str(ROOT / "sample.mp4")], check=True, timeout=30)
print("Fixtures: real 3-page Chinese PDF, Markdown with TeX/table/code/CJK/image, JSON+ZIP XMind with 2 sheets and preserved attachment, 3-second audio/video MP4.")
