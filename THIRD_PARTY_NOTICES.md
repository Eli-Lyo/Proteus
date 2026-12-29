# Proteus third-party notices

This inventory covers the Windows x64 0.1.0-rc.7 portable build and Studio 1.2.0. Proteus project code is distributed under **GPL-3.0-only**. The [attribution and origin terms](AUTHORS.md) apply to marked Proteus material only. Each third-party work retains its copyright, terms and notices. The tables identify the principal dependencies. Keep the full license, author and patent files that accompany the binaries.

Open **Settings → Third-party licenses…** to read the [Chinese review guide](docs/LICENSING.zh-CN.md) and search individual terms offline. See [RC1 dependency evidence](docs/RC1-DEPENDENCIES.md) for the versions and checks behind this inventory. The [redistribution review](docs/REDISTRIBUTION.md) records source availability and remaining checks. In a source delivery, the archive named `Proteus-v0.1.0-rc.7-source.zip` contains Proteus and its recipes. The additional `Proteus-v0.1.0-rc.7-cached-sources.zip` contains selected upstream sources. The [upstream manifest](docs/UPSTREAM.tsv) also provides direct download locations and SHA-256 digests. Package paths below refer to the extracted portable folder. Build recipe paths refer to the Proteus source tree.

## Portable runtime

| Component | Version and use | Terms and included material |
| --- | --- | --- |
| Qt | 6.12.1, shared Core, Gui, Widgets, Svg, platform, style and image plugins | LGPLv3 and GPLv3 options for runtime modules. See `notices/qt/` for license texts and the Qt Base, SVG, Image Formats and Translations CycloneDX inventories. These SDK inventories also list tools outside the release. |
| Qt Translations | 6.12.1, merged Qt Base catalogs | BSD-3-Clause per the translation inventory. See the notice below. |
| Microsoft Visual C++ | 2022 x64 VC143 runtime, reference build 14.44.35211.0 | Microsoft terms. See `notices/RuntimeNotices.txt` for the five redistributable DLL names. |
| libheif | 1.23.7, shared, AV1 and uncompressed images | LGPLv3 library text in `notices/*-COPYING.txt`. HEVC image decoding is disabled. |
| AOMedia AV1 | 3.15.3, decoder for HEIF/AVIF | BSD-2-Clause, authors and patent terms in `notices/libaom-*`. |
| JPEG XL | libjxl 0.13.0 decoder | BSD-3-Clause, authors and patent terms in `notices/libjxl-*`. |
| JPEG XL dependencies | Brotli 1.2.1, Highway 1.2.0, skcms 96d9171 | MIT, Apache-2.0 / BSD-3-Clause and BSD-3-Clause respectively. See `notices/`. |
| Structured data | libyaml 0.2.7 and toml++ 3.4.0 | MIT. See `notices/data/`. `cmake/DataFormats.cmake` applies a dotted-key depth limit to the generated toml++ header. |
| ZIP handling | miniz 3.1.2 | MIT, `notices/miniz-LICENSE.txt`. |
| Archive worker | libarchive 3.8.12, liblzma from XZ 5.8.5 and zlib 1.4 | BSD-style with per-file terms, 0BSD for liblzma, and zlib license. See `tools/archive/notices/`. |
| PDF worker | [PDFium binaries](https://github.com/bblanchon/pdfium-binaries/releases/tag/chromium%2F8230), Chromium 8230 | MIT packaging, BSD-3-Clause PDFium and separate bundled components. Keep `tools/pdf/LICENSE` and the complete `tools/pdf/licenses/` directory, including the Rust library inventory. |

The [Qt attribution file](third_party/redistribution/Qt-Attributions.txt) includes third-party copyright notices and license texts for the deployed kit. This software is based in part on the work of the Independent JPEG Group. Portions of this software are copyright (c) 2026 The FreeType Project (www.freetype.org). All rights reserved.

Qt is copyright (C) The Qt Company Ltd. and other contributors. Office applications are supplied by the user. See the [Qt 6.12.1 submodule archive](https://download.qt.io/archive/qt/6.12/6.12.1/submodules/) for Qt sources.

## Media engines

Proteus uses [FFmpeg](https://ffmpeg.org/) 9.1. The core and Studio each run their own FFmpeg and FFprobe executables with shared libraries. Both configurations enable GPL and version 3 features. The core stores the GPLv3 text, configuration and notices in `tools/ffmpeg/`. Studio stores them in `extensions/studio/notices/`. The configurations are recorded in `cmake/BuildFFmpeg.cmake` and `tools/pro_video/Build.cmake`. The retired standalone audio recipe does not describe the current Studio package.

| Library or runtime | Package version | Terms and location |
| --- | --- | --- |
| Media codec selection | FFmpeg 9.1 | `cmake/MediaCodecs.cmake` restricts both builds. Media Foundation, AVC, HEVC and AAC codecs are disabled. |
| [LAME](https://lame.sourceforge.io/) and mpg123 | 4.1-1 and 1.34.1-1 | GNU Library GPL v2 text for LAME, LGPLv2.1 for mpg123. See `lame-*` and `mpg123-COPYING.txt`. mpg123 is copyright (c) 1995–2020 by Michael Hipp and others. |
| Ogg, Vorbis, Opus | 1.3.6-1, 1.3.7-3, 1.6.1-2 | BSD-style. See `libogg-COPYING.txt`, `libvorbis-COPYING.txt` and `opus-COPYING.txt`. |
| libvpx and dav1d | 1.17.0-1 and 1.5.5-1 | BSD-style. Retain the associated patent and author notices. |
| zlib and GNU libiconv | 1.4-3 and libiconv 1.17 rebuilt from source | zlib and LGPL-2.1-or-later. See the core `tools/ffmpeg/notices/` source and license records. |
| MinGW-w64, winpthreads, GCC runtimes | rt_v13 (13.x), 0.5.0, 15.2.0 | See MinGW and winpthreads terms and GCC GPLv3 with the GCC Runtime Library Exception in the media notices. |
| Studio additions | AOM 3.15.3-1, WebP 1.6.0-1 | BSD-style terms for AOM and WebP. See `extensions/studio/notices/SOURCES.txt` and the accompanying licenses and patent notices. |

The [MSYS2 receipt table](third_party/redistribution/MSYS2-Receipts.tsv) pairs each codec package with its upstream recipe and source archive. Studio 1.2.0 carries these records in its notices directory. Keep the core notices and source information with the expansion.

Both media engines use the same [runtime inventory](third_party/redistribution/MediaRuntime.tsv). It includes the vendor copy of libiconv for toolchain identification. Both engines link a fresh build of GNU libiconv 1.17 with the first three [vendor patches](third_party/redistribution/MediaPatches.tsv). See [source access](SOURCE-ACCESS.txt) and the [RC7 review](docs/RC7-REVIEW.zh-CN.md).

The core `tools/ffmpeg/notices/SOURCES.txt` identifies upstream projects, MSYS2 source packages, binary package revisions and checksums. Studio adds a compiler compatibility shim in `tools/pro_video/Build.cmake`. Preserve this recipe with the source release. See the [FFmpeg source archive](https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz) and [MSYS2 package recipes](https://github.com/msys2/MINGW-packages).

## Studio workers

The following paths are relative to `extensions/studio/notices/`.

| Component | Version | Terms and notices |
| --- | --- | --- |
| LibRaw | 0.22.3 shared library | LGPLv2.1 selected from the LGPLv2.1 / CDDL 1.0 options, with supplemental notices. See the [rebuild instructions](docs/BUILD.md). See `raw/LibRaw-*`. |
| libjpeg-turbo and zlib | 3.2.0 and 1.4 | IJG, BSD-style and zlib. This software is based in part on the work of the Independent JPEG Group. See `raw/`. |
| TinyEXR, OpenJPEG, LibTIFF | 1.0.13, 2.5.4, 4.7.2 | BSD-3-Clause including OpenEXR code, BSD-2-Clause and LibTIFF terms. See `imaging/`. |
| WOFF2, Brotli, miniz | WOFF2 commit `116d85cea28f27754acda0d0469ff8c0cc92e593`, Brotli 1.2.1, miniz 3.1.2 | MIT. See `fonts/`. |

The vector, color and subtitle workers reuse the host Qt runtime. See `vector/SOURCES.txt` and `color/README.txt`. Studio uses the combined media engine described above.

## Built-in office conversion

The core includes an automation worker and export filter mappings. The matching sources are `tools/OfficeWorker.cpp` and `src/engines/document/DocumentEngine.cpp`. Office conversions require a compatible installation of Microsoft Word, Excel, PowerPoint or LibreOffice. No office suite, installer, artwork or language resources are distributed. Product names identify supported applications only. No endorsement is implied.

## Qt Translations — BSD 3-Clause

Copyright (C) The Qt Company Ltd. and other contributors.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
