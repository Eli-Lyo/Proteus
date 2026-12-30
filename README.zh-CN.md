<h1 align="center">
  <img src="resources/icons/proteus.png" width="104" height="104" alt="Proteus 标志"><br>
  Proteus
</h1>

**Windows x64 · v0.1.0-rc.7** · [English](README.md) · 简体中文

**原始创作者 [Eli-Lyo](https://github.com/Eli-Lyo)**　官方本体、扩展和更新永远免费。每个版本都会公开源代码与构建说明。Proteus 允许商用、修改和依照 GPLv3 收费分发。请保留[原始署名](AUTHORS.md)。[RC7 核查报告](docs/RC7-REVIEW.zh-CN.md)列出了成品公开前的待办事项。

谨以 Proteus 向 Linus Torvalds 通过 Linux 倡导的开放协作精神致敬。

Proteus 是一款免安装的离线文件转换工具。你可以批量转照片、给音视频转码、拆分 PDF、解压文件或把 CSV 表格转成 JSON。还可直接调用本机的办公软件转换文档。

[选择下载包](#选择下载包) · [中文使用手册](docs/Proteus%20使用手册.txt) · [格式支持表](docs/FORMATS.md) · [扩展中心](docs/EXPANSIONS.md) · [从源码构建](docs/BUILD.md)

![启用 Studio 后批量将 8 张图片转为 WebP，已完成 6 张](docs/screenshots/main.png)

## 选择下载包

首次使用时，请在对应版本的发行附件里选择 **Windows 便携版 ZIP**。完整解压到可写目录，保留所有 DLL 和子文件夹，双击 `Proteus.exe` 即可启动。源码压缩包供开发者使用。

| 文件 | 用途 |
| --- | --- |
| [`Proteus-v0.1.0-rc.7-win-x64.zip`](https://github.com/Eli-Lyo/Proteus/releases/download/v0.1.0-rc.7/Proteus-v0.1.0-rc.7-win-x64.zip) | **软件本体**。内置图片、音视频、PDF、压缩包、数据和[办公文档转换](docs/FORMATS.md#office-documents)。 |
| [`Proteus-Studio-1.2.0.prex`](https://github.com/Eli-Lyo/Proteus/releases/download/v0.1.0-rc.7/Proteus-Studio-1.2.0.prex) | **可选**。增加 RAW 显影、符合条件的相机 RAW 转 DNG、HDR、专业音视频、动画、字幕、矢量图、字体和 LUT 工具。 |

在 **设置 → 第三方许可证…** 中离线搜索原文，或阅读[中高风险条款与处理说明](docs/LICENSING.zh-CN.md)。

打开「设置 → 办公转换」可查看本机已检测到的 Word、Excel、PowerPoint 或 LibreOffice。办公转换需要本机安装相应程序。旧版 Office 扩展可在「扩展」中卸载。原格式复制、PDF 工具和内置数据转换可独立使用。干净的 Windows 10 和 11 环境仍待验证。

RC7 尚未进行代码签名。可按[离线自检说明](docs/COMPATIBILITY.md)验证便携包。请在“扩展”里先卸载旧版 Studio，再安装 1.2.0。

**测试版媒体限制**　本版不支持 H.264、H.265/HEVC、AAC 和 HEIC 转换。MP4、MOV、MKV、M4A 文件能否导入取决于内部编码。视频推荐 WebM。MP4 输出为 VP9 + Opus，部分播放器不兼容。MOV 输出为 MJPEG + PCM，文件较大。M4A 输出为 ALAC。安装系统扩展不会改变这些限制。

下载后可对照 `SHA256SUMS.txt` 核对文件。首次启动默认为英文，通过 **Settings → Language → 简体中文** 切换界面，也可选择繁體中文。

扩展包无需解压。一次将一个 `.prex` 拖入主窗口，核对名称后点击「安装」。也可以打开「扩展 → 从本地安装…」。[查看扩展安装说明](docs/EXPANSIONS.md#install-a-package)。

## 批量转换

1. 拖入本地文件，或按 **Ctrl+O** 添加。程序会自动分类。若一次选中多个类别，选择本次要处理的一类。
2. 勾选需要转换的行。「目标格式」只列出所有勾选项都支持的结果。要试试图中的转换，可同时勾选 JPEG 和 PNG 图片，选择 WebP。图中的 DNG 需要 Studio。
3. 选择已有的输出文件夹，按 **Ctrl+Enter** 开始。通过进度条查看进展，完成后点击「打开文件夹」。

程序保留原文件，遇到重名会自动编号。如果这批图片里还有 WebP，程序会按默认设置将它原样复制到目标目录。「移除勾选项」和 **Delete** 只清理队列，不会删除磁盘上的文件。

## 项目资料

- [格式、限制与输出规则](docs/FORMATS.md) · [性能说明](docs/PERFORMANCE.md) · [更新记录](CHANGELOG.md)
- [使用 C++20 和 Qt 6 构建](docs/BUILD.md) · [参与开发](CONTRIBUTING.md) · [安全问题反馈](SECURITY.md)

欢迎按 [GPL-3.0-only](LICENSE) 研究、修改、创建分支和再分发 Proteus。请保留原始创作者署名，清楚标明自己的修改。有关指定文件适用的 GPL 第 7 条附加条款，请阅读[署名与来源声明](AUTHORS.md)。第三方组件保留[各自的许可条款](THIRD_PARTY_NOTICES.md)。分发构建产物前请阅读[再分发说明](docs/REDISTRIBUTION.md)。
