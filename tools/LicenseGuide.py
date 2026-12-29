# SPDX-License-Identifier: GPL-3.0-only
# Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
"""Make a single offline reading copy from the reviewed local originals."""
import re
from html import escape
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FILES = {
    "LICENSE": ("GPL 3.0", "6. Conveying Non-Source Forms."),
    "third_party/ffmpeg/FFmpeg-COPYING.LGPLv3.txt": ("LGPL 3.0", "4. Combined Works."),
    "third_party/pro-raw/LibRaw-LICENSE.LGPL.txt": ("LGPL 2.1", "6. As an exception"),
    "third_party/pro-raw/LibRaw-COPYRIGHT.txt": ("LibRaw", "LibRaw is free software"),
    "third_party/ffmpeg/lame-COPYING.txt": ("GNU Library GPL 2.0", "6. As an exception"),
    "third_party/ffmpeg/FFmpeg-COPYING.LGPLv2.1.txt": ("LGPL 2.1 · FFmpeg", "6. As an exception"),
    "third_party/ffmpeg/FFmpeg-LICENSE.md": ("FFmpeg", "GPL"),
    "third_party/ffmpeg/libvpx-PATENTS.txt": ("libvpx", "Additional IP Rights Grant"),
    "third_party/ffmpeg/dav1d-PATENTS.txt": ("dav1d", "Patent License"),
    "third_party/ffmpeg/GCC-COPYING.RUNTIME.txt": ("GCC 例外 3.1", "1. Grant of Additional Permission."),
    "AUTHORS.md": ("署名条款", "Attribution and origin"),
    "THIRD_PARTY_NOTICES.md": ("组件清单", "Portable runtime"),
    "docs/BUILD.md": ("构建指南", "Rebuild Studio with a modified LibRaw"),
    "docs/REDISTRIBUTION.md": ("分发检查", "Delivery checks"),
    "docs/RC7-REVIEW.zh-CN.md": ("RC7 核查结论", "尚未消除的公开分发风险"),
    "third_party/ffmpeg/libiconv-COPYING.LIB.txt": ("libiconv · LGPL 2.1", "6. As an exception"),
    "docs/UPSTREAM.tsv": ("上游来源", "filename"),
}
HEAD = """<!doctype html><html lang="zh-CN"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Proteus RC7 · 第三方许可审阅</title><style>
*{box-sizing:border-box}body{margin:0;color:#193045;background:#f6f7f8;font:16px/1.85 system-ui,'Microsoft YaHei',sans-serif}
main{max-width:1060px;margin:auto;padding:36px 5% 100px}h1{font-size:clamp(26px,4vw,41px);line-height:1.3}
h2{line-height:1.4;margin:0 0 16px;font-size:22px}p{margin:13px 0}
article,section{background:white;padding:clamp(16px,3vw,32px);margin:24px 0;border:1px solid #d9e1e7;border-radius:12px}
.high{border-top:4px solid #b84429}.mid{border-top:4px solid #b98813}.high h2{color:#98341b}.mid h2{color:#805109}
a{color:#005f7a;text-underline-offset:4px}nav a{display:block}nav{columns:2;column-gap:32px}
small{font-weight:600;color:#446573;letter-spacing:1px}pre{white-space:pre-wrap;overflow-wrap:anywhere;font:14px/1.55 Consolas,monospace}
mark{background:#ffebac}mark:target{background:#ffcf45}mark,section,article{scroll-margin-top:40px}
.back{position:fixed;bottom:18px;right:18px;background:#103e50;color:white;padding:7px 15px;border-radius:7px}
@media(max-width:740px){nav{columns:1}}@media print{.back{display:none}body{background:white}section{break-before:page}}
</style><main id="top"><small>PROTEUS　 /　 WINDOWS X64　 /　 RC7</small>
<h1>第三方许可审阅</h1><p>先选风险项，再点击正文中的许可证名称，跳至随包英文原文。黄色标记指向首个相关条款。
按 Ctrl + F 可全文搜索，按 Alt + ← 可返回上次阅读位置。上游网站链接需要联网。</p>"""


def create_guide(output):
    originals = []
    links = {}
    directory = []
    for i, (path, (title, key)) in enumerate(FILES.items()):
        text = (ROOT / path).read_text("utf-8-sig").replace("\f", "\n")
        before, match, after = text.partition(key)
        if not match:
            raise ValueError(f"Review clause locator for {path}")
        links[path] = f"#clause{i}"
        directory.append(f'<a href="#doc{i}">{escape(title)}</a>')
        originals.append(f'<section id="doc{i}"><h2>{escape(title)}</h2><small>{path}</small>'
                         f'<pre lang="en">{escape(before)}<mark id="clause{i}">{escape(match)}</mark>'
                         f'{escape(after)}</pre></section>')

    def anchor(match):
        label, href = match.groups()
        if not href.startswith("https://"):
            key = href[3:] if href.startswith("../") else "docs/" + href
            href = links[key]
        return f'<a href="{href}">{label}</a>'

    def render(text):
        safe = re.sub(r"\*\*([^*]+)\*\*", r"<strong>\1</strong>", escape(text))
        return re.sub(r"\[([^]]+)\]\(([^)]+)\)", anchor, safe)

    text = (ROOT / "docs/LICENSING.zh-CN.md").read_text("utf-8")
    intro, *parts = text.split("\n## ")
    articles, toc = [], []
    for i, part in enumerate(parts):
        title, body = part.split("\n", 1)
        css = {"高": "high", "中": "mid"}.get(title[0], "")
        toc.append(f'<a href="#risk{i}">{escape(title)}</a>')
        paragraphs = "".join(f"<p>{render(p)}</p>" for p in body.strip().split("\n\n"))
        articles.append(f'<article class="{css}" id="risk{i}"><h2>{escape(title)}</h2>{paragraphs}</article>')
    with output.open("x", encoding="utf-8") as out:
        out.write(HEAD + "<nav>" + "".join(toc) + "</nav>")
        for p in intro.split("\n\n")[1:]:
            out.write(f"<p>{render(p)}</p>")
        out.write('<h2>原文目录</h2><nav>' + "".join(directory) + "</nav>")
        out.write("".join(articles + originals) + '<a class="back" href="#top">回到目录 ↑</a></main></html>')


if __name__ == "__main__":
    import sys
    create_guide(Path(sys.argv[1]))
