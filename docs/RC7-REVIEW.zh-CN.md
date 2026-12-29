# Proteus RC7 核查结论

Windows x64 公开测试版 0.1.0-rc.7，配套 Studio 1.2.0。作者为 [Eli-Lyo](https://github.com/Eli-Lyo)。

## 媒体范围

- 两套 FFmpeg 9.1 均通过 cmake/MediaCodecs.cmake 列出允许的编解码器。已关闭 Media Foundation 和硬件加速，移除 H.264、H.265/HEVC、AAC 编解码和 HEIC 输入。系统扩展不会改变这些限制。
- MP4 和 MOV 是容器。本体输出 MP4 使用 VP9 和 Opus，部分设备不支持这种组合。MOV 使用 MJPEG 和 PCM，输出较大。M4A 使用 ALAC。优先推荐 WebM。
- 扩展包的 AV1 输出可以保留 Opus 音轨。旧版 Studio 只能校验后卸载。办公文档转换沿用用户的本地软件。
- 检查实际成品的编解码器注册表、编译选项和链接记录。第三方源码存档包含上游完整源码，包括本次未编译的可选功能。

## 尚未消除的公开分发风险

移除上述编解码器降低了本版的授权复杂度。随附的 AOM、VPx 及其他许可文件各有适用范围，无法证明所有地区的第三方专利均已覆盖。请结合用途与地区核对。

源码、构建脚本、依赖来源、已知补丁和许可声明见 SOURCE-ACCESS.txt、docs/LICENSING.zh-CN.md 和 docs/REDISTRIBUTION.md。工具链和预编译依赖仍有来源核实及独立复现的限制。

程序尚未签名。Windows 11 与独立干净环境仍待测试。测试版使用前请保留原文件和备份。
