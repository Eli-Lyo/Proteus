# RC1 dependency evidence

This record covers the Windows x64 reference inputs for Proteus 0.1.0-rc.1, Studio 1.0.2 and Office 26.8.4. Use it with the [license inventory](../THIRD_PARTY_NOTICES.md), [upstream source manifest](UPSTREAM.tsv) and [distribution checklist](REDISTRIBUTION.md). Recheck changed inputs. The checks establish the origin of identified files and recipes. They cannot establish the distributor’s license rights or guarantee a byte-identical rebuild.

## Media libraries

**12 matching source and binary packages.** The [MSYS2 receipt table](../third_party/redistribution/MSYS2-Receipts.tsv) lists each binary and source digest and both independently read recipe digests. The core uses nine media packages. Studio uses those nine and adds x265, AOM and WebP. Both builds also use NASM and pkgconf during compilation.

| Check | Result |
| --- | --- |
| Binary archive | Each digest matches the corresponding `mingw_package` pin in `cmake/BuildFFmpeg.cmake` or `tools/pro_video/Build.cmake`. |
| Upstream archive | All 12 match `docs/UPSTREAM.tsv`. The previous local audit checked the detached signatures with the MSYS2 keyring identified in the [distribution checklist](REDISTRIBUTION.md). |
| Identity and revision | The binary `.PKGINFO` and `.BUILDINFO` package base and version match the source `.SRCINFO` base, version and release for every row. Binary `libx264` comes from source package `x264`. |
| Build recipe | For every row the SHA-256 of the unmodified source `PKGBUILD` bytes equals `pkgbuild_sha256sum` in the corresponding binary `.BUILDINFO`. |
| Source inputs | The individual recipe checksums match 11 upstream tarballs and 17 patches. Four nested signature files are marked `SKIP` by the recipes. The x264 source package includes a Git pack whose index contains the pinned object `b35605ace3ddf7c1a5d67a2eb553f034aef41d55`. |

To repeat these checks, read the package metadata with an archive reader, using the filenames in the receipt table. Compare the archive bytes and the extracted recipe bytes without newline conversion. Compare each local source and patch with its matching checksum entry in `.SRCINFO`. The upstream Git reference for x264 is a separate check. The table records the original MSYS2 build recipes. The Proteus Studio recipe also changes the local `x265.pc` link flags and generates a two-function compatibility shim. Keep that CMake recipe in the release source tree.

The x265 4.4 source header permits GPL version 2 or later. The x265 component was retired after RC5. Both media builds enable GPL and version 3 options. The FFmpeg source, actual build configuration, combined core and Studio notices and MSYS2 source packages belong together. See [FFmpeg licensing](https://ffmpeg.org/legal.html).

### Compiler inputs

The selected toolchain is [MinGW-Builds 15.2.0, runtime 13, revision 1](https://github.com/niXman/mingw-builds-binaries/releases/tag/15.2.0-rt_v13-rev1). These are local compiler and archive identifications. They do not imply that every object in a static library was linked.

| File | SHA-256 |
| --- | --- |
| `gcc.exe` | `27346069ee4156ee7b10fa031fa8c57107983ecb2e775fad650c8735ddd32106` |
| `libiconv.a` | `78fe6d2a9820854dfcf376ba37d6accb38428d8cd1b273737f29d9f2ab5d3fb8` |
| `libwinpthread.a` | `39e7a2e2c153c494b2a036e19d1930007cb13f19bacb12afd0499e24030136e1` |
| `libstdc++.a` | `a3730a9d410eed4867a4c33c5a8d2e62c7c3b95e33c1d4d3fbf2c32360a04d4b` |

The compiler pin and the libiconv and winpthreads archive digests match the build recipe and `third_party/ffmpeg/SOURCES.txt`. Retain the licenses and GCC Runtime Library Exception with the binaries. Additional source references are [GNU libiconv 1.17](https://ftp.gnu.org/gnu/libiconv/libiconv-1.17.tar.gz), [MinGW-w64 v13.0.0](https://github.com/mingw-w64/mingw-w64/tree/v13.0.0) and [GCC 15.2.0](https://ftp.gnu.org/gnu/gcc/gcc-15.2.0/gcc-15.2.0.tar.xz). Review exact toolchain patches and any required source or relinking materials for runtime code before redistribution. The project source cache does not include this toolchain.

## Qt

The reference kit is shared Qt 6.12.1 for MSVC x64. All 16 Qt binaries in the portable inventory matched the kit byte for byte. The four libraries are Core, Gui, Widgets and Svg. Plugins cover Windows, Modern Windows Style, SVG icons and GIF, ICNS, ICO, JPEG, SVG, TGA, TIFF, WBMP and WebP images. The two Chinese Qt Base catalogs are merged at build time.

The kit’s Qt Base and Image Formats configuration summaries select bundled zlib, PCRE2, FreeType, HarfBuzz, JPEG, PNG, TIFF and WebP. The [Qt attribution file](../third_party/redistribution/Qt-Attributions.txt) collects 44 relevant source attribution entries and 41 separate notice or license files from the corresponding source modules and SDK SPDX data. Entries include platform-conditional code. Keep the four CycloneDX inventories, full GPLv3 and LGPLv3 texts, Qt translations notice and these third-party texts with the distribution.

See [Qt third-party code](https://doc.qt.io/qt-6/licenses-used-in-qt.html) and [Qt licensing guidance](https://www.qt.io/development/open-source-lgpl-obligations). The four [module archives](https://download.qt.io/archive/qt/6.12/6.12.1/submodules/) are identified by filename and SHA-256 in `docs/UPSTREAM.tsv`. They are included when exporting dependency sources with `-IncludeUpstream`.

## Microsoft Visual C++ runtime

Five version 14.44.35211.0 files from `VC/Redist/MSVC/14.44.35112/x64/Microsoft.VC143.CRT` matched the reference deployment byte for byte. All five original Authenticode signatures validated on the review host. The Microsoft signatures apply only to those DLLs.

| File | SHA-256 |
| --- | --- |
| `msvcp140.dll` | `0f885b509a685d2bbfa652fed26b5fb31d88fbdab0a978c641d1c7b8aa460aa9` |
| `msvcp140_1.dll` | `bfad5aef4c63a669e3c140655cdfdf395b6c979b400a447bd5dcb65ed8826c3d` |
| `msvcp140_2.dll` | `3ea06f0ee098b4823cb79599df3780e7f23cce52c19aac31d2a0d47efe33a5e9` |
| `vcruntime140.dll` | `d5e4d9a3e835fa679450145d6a7d94e36573a509317111904d9b3712c30d9066` |
| `vcruntime140_1.dll` | `1f2d41c4aa5db0bc33ebf7b66d72943a817d7ce6cbe880502a9403823633093f` |

The five paths are inside the Visual C++ runtime redistribution tree and outside its debug exclusions. The [Visual Studio 2022 redistribution list](https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution) and [deployment guidance](https://learn.microsoft.com/en-us/cpp/windows/redistributing-visual-cpp-files?view=msvc-170) condition redistribution on the applicable Visual Studio license and unmodified files. Confirm that the distributing individual or organization is entitled to distribute the runtime under its own agreement.

## Office expansion

The [upstream Windows x64 MSI](https://download.documentfoundation.org/libreoffice/stable/26.8.4/win/x86_64/LibreOffice_26.8.4_Win_x86-64.msi.mirrorlist) had a valid Authenticode signature from The Document Foundation on the review host. Its SHA-256 matched `cmake/PackageOfficeExtension.cmake`. The extracted `program/version.ini` build ID is `5c56e20be6e87f32decd2f2b2a1193561a2fb49b`, the [26.8.4.1 source revision](https://git.libreoffice.org/core/+/5c56e20be6e87f32decd2f2b2a1193561a2fb49b). The separately assembled Proteus expansion has its own integrity checks.

| Item | Reference check |
| --- | --- |
| Installer SHA-256 | `ee44cbdb322e78eb730ccc4f6a3363443f71918b8ac7970dd3297a44da4588db` |
| Runtime files | 3,755 unique files plus one Proteus manifest. The digest of sorted `SHA256  relative/path` records with LF endings, excluding that manifest, matches `53fb9766ef32622c49217ca0d0475ed29f79473deb9a545a1f133e9175e365a9`. |
| Preserved legal material | `LICENSE.html`, `license.txt`, `NOTICE`, `CREDITS.fodt` and embedded notices in the original file layout. |
| Selection | `tools/ExtractOffice.cpp` selects a subset of the MSI. It omits optional extension packs, help, templates and other directories and filters selected UI locale resources. |
| Additional material | 39 JARs, 21 ZIPs and five wordbooks in `share/wordbook`. A filename scan of the payload and one level of nested JAR/ZIP entries found no standalone TTF, OTF, WOFF, WOFF2, PFA, PFB, AFF or OXT files. This check does not classify data embedded in compiled resources or establish the licenses for individual assets. |
| Branding | The subset retains upstream splash artwork, logos and vendor metadata. It also retains upstream update URLs. Describe it as an independently packaged, optional runtime. Do not imply upstream sponsorship or guarantee the network behavior of external office programs. |

Provide recipients with the [LibreOffice sources](https://download.documentfoundation.org/libreoffice/src/26.8.4/) and the versioned retrieval instructions in `docs/UPSTREAM.tsv`. The source set includes dictionaries, help and translations even though some corresponding features are omitted. Preserve [LibreOffice’s license notices](https://www.libreoffice.org/about-us/licenses/). [MPL 2.0 sections 2.3 and 3.2](https://www.mozilla.org/en-US/MPL/2.0/) address trademark limitations and source availability respectively. Review the [trademark policy linked by the project](https://wiki.documentfoundation.org/TradeMark_Policy) for this repackaged subset and the terms of the retained artwork, wordbooks and JARs before publishing it. A valid MSI signature alone cannot settle these questions.

## Project examples

The project keeps small synthetic image and slide fixtures for regression tests. The generated examples and public demo screenshots are separate from external camera samples used for local integration tests. The latter stay outside Git and the release archives. Check all new fixtures for provenance, attribution, document metadata, thumbnails and private paths before including them.
