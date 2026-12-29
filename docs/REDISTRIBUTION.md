# RC7 redistribution review

See the [RC7 license review in Simplified Chinese](LICENSING.zh-CN.md) for the key clauses. The [earlier Windows x64 reference checks](RC1-DEPENDENCIES.md) cover Proteus 0.1.0-rc.1, Studio 1.0.2 and Office 26.8.4. The maintainer must review the final delivery method and rights for the exact files being redistributed. This record documents engineering checks and does not certify legal compliance.

## RC7 release boundaries

The test release includes the core and Studio. Review these files before redistribution. The HTML reading copy includes the verbatim terms in context. Its navigation and highlighting are reading aids.

- **Media.** The two builds emit private GNU linker maps. The release tool matches all 17 FFmpeg output files to the packaged bytes and checks GPL, version3, disabled Media Foundation, restricted codec lists and nonfree flags. It checks the recipe, cached package digest and source record for 10 media dependencies. The release gate inspects the codec registries in both builds. Each row of `media-links.tsv` counts distinct archive member names seen in the matching map. A reference can be an import stub or a discarded section. It does not prove that every member is live. The maps themselves contain local paths and stay private. Preserve the unstripped build inputs locally for review.
- **Relinking.** The official Studio receipt checks cannot be bypassed by swapping DLLs. Use the [local LibRaw build](BUILD.md) for the LGPL 2.1 section 6(a) path. Distribute the library sources, corresponding application sources, changes, notices and instructions together. Test a modified library and its rebuilt host, then confirm the standard host rejects the same package. Confirm recipients can repeat this without access to private caches.
- **Runtime code.** Both avcodec maps include libiconv, LAME, mpg123 and GCC runtime members. RC7 builds libiconv 1.17 separately for each engine. It checks the complete compiler archive and 23 selected files. The [patch inventory](../third_party/redistribution/MediaPatches.tsv) records 17 patches in vendor order. CheckRuntimeSources.py validates them against the source archives. Vendor metadata does not establish the exact commit of the v13.x branch. The separate 13.0.0 tag is for comparison. Check the applicable scope of the runtime exception before distributing. Do not rely solely on the presence of the runtime license text.
- **Office.** The core contains the Microsoft automation worker and compiled LibreOffice filter mappings. Check the worker against the build digest. External office suites are provided by the user. Keep retired installers and application files out of the distribution.
- **Inventory.** `Proteus.cdx.json` describes the principal libraries from [the component table](COMPONENTS.tsv) and hashes the packages and executable files. License labels describe selected terms or point to the notices. See the Qt and PDFium inventories for embedded components. The inventory includes the Office worker and does not resolve every transitive dependency.
- **Media scope.** RC7 removes AVC, HEVC and AAC codecs from both builds and disables HEIC imports. Preserve patent notices for codecs in use. Assess any additional obligations in each distribution territory.

## Reproduce the local source audit

Use Windows PowerShell 5.1 or PowerShell 7 in the source root. The first command checks all pinned upstream **source archives** used by the core. The second adds Studio and the separately collected Qt and media archives, then writes a ZIP. The parent directory must exist. Choose an unused filename.

```powershell
.\tools\ExportDependencySources.ps1 -CoreOnly
.\tools\ExportDependencySources.ps1 -IncludeUpstream -Output .\build\Proteus-v0.1.0-rc.7-cached-sources.zip
```

Without `-Output` the script only checks the selected inputs. To audit custom CMake caches use `-CodecCache` and `-ToolCache` with the same directories supplied for `ENGINEER_CODEC_CACHE` and `ENGINEER_TOOL_CACHE`. It reads source pins from the build recipes without invoking CMake or a downloader. A missing file, different digest or unexpected number of pins stops export. Existing destination files are preserved.

The reference cache has **16 core paths** and **23 paths including Studio**. Archive and imaging builds use the same upstream zlib release under two paths. The core and Studio build caches have **22 unique source archive digests**. With the additional upstream set the count is **41 unique archives across 42 paths**. `SOURCES.tsv` lists the cache path, SHA-256, recipe and upstream URL for each reference. When several build recipes consume a single path it appears several times in the table and once in the ZIP. `SHA256SUMS.txt` inside this ZIP covers all its other entries. The release-level checksum file must cover the complete ZIP.

| Cached sources | Build references |
| --- | --- |
| libaom, libheif, libjxl, Brotli, Highway, skcms | `cmake/BuildImageCodecs.cmake` |
| libyaml, toml++, miniz | `cmake/DataFormats.cmake` and `cmake/PrepareEngines.cmake` |
| libarchive, XZ, zlib | `tools/archive/Build.cmake` |
| FFmpeg 9.1 for both media engines | `cmake/BuildFFmpeg.cmake` and `tools/pro_video/Build.cmake` |
| LibRaw, libjpeg-turbo, zlib, TinyEXR, OpenJPEG, LibTIFF | `cmake/BuildProRaw.cmake` and `cmake/Studio.cmake` |
| WOFF2 | `tools/fonts/Prepare.cmake` |

The ZIP preserves `codec-cache/` and `tool-cache/` paths for extraction under an empty `build/` directory. Additional inputs are needed to build offline. It excludes the PDFium SDK, Qt kit, compiled MSYS2 packages, compiler archives, unrelated files, old cache versions and private fixtures. Keep the matching Proteus source tree with the recipes, patches and installation instructions. Individual archives retain their upstream terms. Review bundled examples and test data before mirroring upstream archives.

## Additional upstream sources

The [source manifest](UPSTREAM.tsv) pins 19 archives (including the two direct libiconv build inputs) for the reference build. It includes four Qt 6.12.1 modules, three runtime source archives, two MinGW snapshots and 10 MSYS2 source packages. The latter include source inputs, recipes and patches for media libraries.

- Qt archive hashes were checked against upstream `.sha256` files. Append `.sha256` to each download URL to retrieve its published digest.
- The original MSYS2 source packages were checked against their detached `.sig` files with GnuPG using an isolated [MSYS2 keyring](https://repo.msys2.org/msys/x86_64/msys2-keyring-1~20261203-1-any.pkg.tar.zst). The signing fingerprint was `5F944B027F7FE2091985AA2EFA11531AA0AA7F57`. Each signature URL is the archive URL with `.sig` appended. The export script verifies pinned SHA-256 digests offline.
- Place these files in `build/tool-cache/distribution/` or the equivalent subfolder of a custom tool cache. Run `.\tools\ExportDependencySources.ps1 -IncludeUpstream` to verify all **42 cache paths**. Supply `-Output` to export them in a separate source archive. The normal portable ZIP contains only the inventory and notices for these sources.

The [MSYS2 receipt table](../third_party/redistribution/MSYS2-Receipts.tsv) confirms the build package name, version and exact recipe hash for each of the 12 source packages. Signatures and digest checks establish provenance within the checked inputs. Further review covers any SDK-specific patches, sources referenced by external build recipes and redistribution rights.

## Release decisions

| Scope | Checks through RC7 | Before making downloads public |
| --- | --- | --- |
| Proteus | License text, public build recipes, source archive and identified local revision. | Make the matching source, build and installation instructions available with every distributed version. Include full notices and a durable download location. |
| Qt | Four source modules, SDK inventories, 16 matching runtime files and [third-party notices](../third_party/redistribution/Qt-Attributions.txt). | Check for any differences between the upstream module sources and the distributed SDK, including build options and patches. Preserve replaceability of the shared libraries. |
| Media and Studio | The [receipt table](../third_party/redistribution/MSYS2-Receipts.tsv) maps binary packages to sources. See `cmake/MediaCodecs.cmake` for changes to FFmpeg. | Provide the exact FFmpeg and worker recipes, patches and applicable library sources. Keep the core notices available to Studio recipients. Review codec patent requirements in the intended markets and any separate obligations for statically linked runtime code. |
| Office | The core uses compatible installations on the user’s PC. The source archive contains its worker and filter logic. | Check the published package list and keep product names limited to compatibility information. |
| Microsoft runtime | Five unchanged VC143 DLLs match the SDK redistribution tree and have valid signatures. | Confirm that the actual distributor holds appropriate rights under its Visual Studio agreement. Keep debug libraries and build tools out of the portable package. |
| PDF and archive | PDFium has its license directory. libarchive and its dependencies have notices and source archives. | Keep `tools/pdf/LICENSE` and `tools/pdf/licenses/` including the Rust inventory. Recheck the packaged notices for each dependency change. |
| Test material | Generated fixtures, synthetic examples and demo screenshots are separated from local camera files. | Recheck screenshot contents and sample metadata whenever they change. Review upstream samples and other ancillary files if mirroring entire dependency archives. |

## Delivery checks

Keep the [original creator credit and origin terms](../AUTHORS.md) with Proteus distributions. Mark independent changes and dates. Offer the matching source and build instructions alongside every official release, including expansions. The official project provides all of these free of charge. The commitment does not restrict third-party pricing under the GPL.

1. Rebuild from a clean checkout and check the exact Studio receipt before distributing the host. A changed notice inside a package changes its receipt. Validate the staged expansions through the installer and follow the compatibility test plan in `docs/COMPATIBILITY.md` where supplied.
2. Extract the source ZIP and verify its revision. The source and dependency archives serve different purposes. Keep `SOURCES.tsv`, the upstream archives and their integrity records alongside the build recipes. Provide actual retrieval instructions with the binaries. Verify access from a separate environment. Check whether all applicable sources, patches, build flags and installation information can be obtained for as long as required.
3. Document any remaining exceptions and recheck all hashes after packaging or signing. Never use an earlier expansion's receipt for a changed payload. Check each optional package separately before distributing it.

For the governing terms, consult the licenses in the packages, [GPLv3 sections 1 and 6](https://choosealicense.com/licenses/gpl-3.0/), [Qt guidance](https://www.qt.io/development/open-source-lgpl-obligations), [FFmpeg licensing](https://ffmpeg.org/legal.html) and [Microsoft's redistribution list](https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution).
