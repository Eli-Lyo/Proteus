# Proteus RC7 许可审阅指南

适用范围为 Windows x64 的 0.1.0-rc.7 和 Studio 1.2.0。原始创作者是 [Eli-Lyo](https://github.com/Eli-Lyo)。本文按公开提供二进制下载时的风险排序。高风险项在解决前应暂停相应包的公开分发。中风险项需要随每次发版复核。等级表示项目尚需完成的工作，不能据此断定某个许可证有问题或已经发生侵权。

先打开[组件清单](../THIRD_PARTY_NOTICES.md)查版本。在软件的“设置”菜单打开第三方许可证，选择原文，搜索下列英文短语。中文说明只帮助定位，适用的原文和各组件自身声明优先。可在便携包的 docs/RC7-REVIEW.zh-CN.md 查看逐项结论。

## 高 · 两套 FFmpeg 的完整对应源码

**覆盖范围**　两套 FFmpeg 9.1 启用了 GPL 和 version3 选项。源码包包含媒体功能清单和构建脚本。详见 [FFmpeg 许可说明](../third_party/ffmpeg/FFmpeg-LICENSE.md)。

**查 [GPLv3 原文](../LICENSE) 第 1、4、5、6(d) 条**　搜索 Corresponding Source 和 equivalent access。发布二进制时，拟在同一下载位置免费提供对应源码、构建安装脚本、必要补丁和配置，让接收者可以获得并修改生成该版本所需的材料。保留版权、许可证、无担保声明，公布修改时标明变化和日期。只有上游主页、版本号、校验值或主程序的源码都不足以证明交付完整。若源码另设服务器，二进制旁应提供清晰指引，分发者仍须保证所需访问。

**RC7 处理**　两套引擎从同一份源码构建 libiconv 并附上对应的 LGPL 2.1 原文。核对 17 个 FFmpeg 文件的编译选项和链接记录、10 个 MSYS2 包的来源和配方。已补充工具链分支快照、补丁和构建参数。仍须确认供应商使用的提交或例外依据，并从交付材料独立重建。禁用 nonfree 只能排除一种已知问题。

## 高 · Studio 的 LibRaw 修改权

**查 [LibRaw 声明](../third_party/pro-raw/LibRaw-COPYRIGHT.txt)和 [LGPL 2.1 第 6 条](../third_party/pro-raw/LibRaw-LICENSE.LGPL.txt)**　搜索 relink 和 reverse engineering。LibRaw 0.22.3 有 LGPL 2.1 和 CDDL 1.0 两种选择。本项目按 LGPL 2.1 第 6(a) 条准备源码重建途径。必须允许用户为自己修改并调试修改，提供库的完整对应源码以及可用于重新链接的程序源码或目标文件。其他作者的附加声明仍需保留。

**实际影响**　官方扩展会核验包内文件，直接替换 DLL 可能被拒绝，不能仅凭使用 DLL 宣称满足第 6(b) 条。RC7 允许以 PROTEUS_LIBRAW_SOURCE 指向自己修改的库，重建本地 Studio、校验清单和匹配的主程序。见[构建步骤](BUILD.md)。分发时须同时提供这条路径所需的源码和构建材料。

## Office · 本体内置本机调用功能

**包内内容**　Proteus 本体包含自有的 Microsoft Office 调用程序和 LibreOffice 格式映射，源码随项目提供。没有捆绑第三方办公套件、安装器、品牌启动图、图标主题、词库或字体。Studio 是唯一可选扩展。

**使用范围**　用户须自行安装可用的桌面办公软件，并遵守相应使用条款。Microsoft Word、Excel、PowerPoint 和 LibreOffice 等名称只用于说明兼容性，不代表软件厂商提供或认可本项目。旧版 Office 扩展已停用，可在扩展中心卸载。

## 高 · 音视频和 HEIC 的专利评估

本体与 Studio 已移除 H.264、HEVC、AAC 编解码和 HEIC 图片读取。保留 AOM、VPx、JPEG XL 等组件的许可与专利文件。发行包启用的编码可由随附的两份 FFmpeg 选项清单和程序实际注册表复核。开源许可证与第三方专利范围不同，分发者仍需按用途和地区评估。

## 中 · Qt 和 libheif

**查 [LGPLv3 第 4 条](../third_party/ffmpeg/FFmpeg-COPYING.LGPLv3.txt)**　搜索 Suitable Shared Library Mechanism。结合 [GPLv3 第 6 条](../LICENSE)阅读。使用方须显著说明库的使用，附 GPL、LGPL 和相应声明，允许为调试库的修改而逆向工程。第 4(d)(1) 条允许兼容的共享库替换机制，第 4(d)(0) 条提供源码及重新组合材料的路径。适用时还要提供安装信息。

核心采用动态加载的 Qt 6.12.1 和 libheif 1.23.7。保持兼容 DLL 可替换，提供相应库源码，保留 Qt 四个模块的清单、第三方声明和翻译许可。改用静态链接、商店封装或安装锁定时须重新审查。参阅 [Qt 官方说明](https://www.qt.io/development/open-source-lgpl-obligations)。

## 中 · 静态音频库和编译器运行库

[GNU Library GPL 2.0 第 6 条](../third_party/ffmpeg/lame-COPYING.txt)及 [LGPL 2.1 第 6 条](../third_party/ffmpeg/FFmpeg-COPYING.LGPLv2.1.txt)涉及 LAME、mpg123、libiconv 等库的重新链接。须分别查各库的版本声明。对被静态并入的代码，保留实际输入和重新链接所需的文件。仅替换 FFmpeg 外层 DLL 不能替代这些材料。

[GCC 运行库例外 3.1](../third_party/ffmpeg/GCC-COPYING.RUNTIME.txt)第 0 至 2 条限定了 Runtime Library 和 Eligible Compilation Process 的范围。需核对具体文件是否带有例外及编译流程是否符合条件。该例外不能推广到 libiconv、MinGW-w64 或 winpthreads 的所有代码。分发前按库分别核对。

## 中 · 署名、修改和收费

[GPLv3 第 4、5、7(b)、7(c)、10 条](../LICENSE)允许修改、再分发和对副本收费。Proteus 官方本体、扩展和更新承诺永久免费。允许个人和企业商用，第三方可按 GPL 收费分发。不得冒充原作者或把独立修改版宣称为官方版本。适用[作者声明](../AUTHORS.md)的文件应保留 Eli-Lyo 及主页链接并标明修改。没有规定固定的界面、标志或启动画面。这些要求只适用于有权附加条件并注明的原创部分。

## 中 · Windows 运行库

五个 VC143 Release DLL 受微软条款约束。打包脚本逐个核对微软签名和 SDK 原件，并排除 Debug 库及构建工具。实际发布者仍须确认其 Visual Studio 使用条款允许相应分发。参阅[微软再分发清单](https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution)。

## 交付前核对

查阅[分发检查表](REDISTRIBUTION.md)及[上游来源](UPSTREAM.tsv)。审阅包中的清单、哈希和测试结果用于核对文件。它们无法单独证明商标、专利、源码交付或所有第三方权利已经解决。
