# Changelog

## 0.1.0-rc.7 · Windows x64 public test

- WebM and MKV use VP9 and Opus. Additional outputs include VP9 MP4, MJPEG MOV, ALAC M4A and Studio AV1.
- Removed H.264, HEVC, HEIC, AAC and the Windows codec adapters. The first unsupported audio or video track blocks conversion.
- Studio 1.2.0 uses the same restricted codec selection. Remove older Studio versions before upgrading.
- Independent Windows 11 testing and code signing are pending.

## 0.1.0-rc.5 · local review

- Include the Office worker and LibreOffice filters in the portable core. Office conversions still require the corresponding local desktop application.
- Show available applications by document type in Settings. Studio is the only installable expansion.
- Ignore old Office 1.0.0 and 26.8.4 installations while allowing verified removal. Check the built-in worker against its build digest.

## 0.1.0-rc.4 · local review

- Replace the bundled office suite with a 48 KiB Office 1.0.0 connector. Enable the connector and install the matching desktop application to convert documents, spreadsheets or presentations.
- Report missing applications separately from a missing connector. Keep PDF tools, built-in data conversion and original-format copies available without Office.
- Reject retired Office 26.8.4 packages and leave verified older installations available for removal. Include the connector alongside Studio in the offline release set.

## 0.1.0-rc.3 · local review

- Clarify commercial use under GPL-3.0-only, keep official downloads free and retain Eli-Lyo attribution.
- Build both FFmpeg variants with the pinned toolchain. Compile libiconv from source and supply the matching LGPL 2.1 text.
- Check actual SDK files, compiler inputs, embedded FFmpeg options, linker maps and source patches at release time.
- Keep Studio 1.0.0 through 1.0.4 installable alongside support for 1.0.5. Document rebuilding a modified library.
- Keep Office under separate review. Supply source archives and icon notices for inspection.
- Add the RC3 review and [source access instructions](SOURCE-ACCESS.txt).

## 0.1.0-rc.2 · local review

- Correct the product name to Proteus. Retain existing settings on the first launch.
- Search 14 offline documents in Settings, including the [Chinese license guide](docs/LICENSING.zh-CN.md).
- Rebuild Studio 1.0.4 and its host with a modified LibRaw. Retain the four earlier Studio receipts.
- Check media link maps, emit a CycloneDX inventory and separate the Office review package from the main files.

- Credit [Eli-Lyo](https://github.com/Eli-Lyo) as the original creator in the source, portable package and **Settings → About Proteus**.
- Document the project's permanent commitment to free official releases and the [GPL section 7 attribution and origin terms](AUTHORS.md) for marked files.

## 0.1.0-rc.1 — local release candidate

- Rebuilt the media and image engines in a neutral build directory. Studio 1.0.2 carries x265 notices and media source receipts. The host accepts unmodified Studio 1.0.0 and 1.0.1 packages as well.
- Check for the Windows media components required by Office 26.8.4, explain missing prerequisites and preserve local provider fallback.
- Added [portable acceptance tests](docs/COMPATIBILITY.md), an isolated GUI self-test, dependency evidence and a path scan at packaging time.
- Replaced Office test presentations and the camera test with repeatable generated fixtures. Updated both manuals and the offline verification steps.

## 0.1.0-beta.3 — local beta for review

- Adopted GPL-3.0-only for Proteus code. Added third-party inventories and a checklist for distributing the optional engines.
- Added public PowerShell build and packaging commands, an explicit portable file list, a source export from the committed tree and SHA-256 checksums.
- Added English and Simplified Chinese home pages, screenshots, format and expansion guides, and the complete Chinese manual in the portable ZIP.
- Displayed the prerelease version in the application and Windows file properties. Studio 1.0.1 and Office 26.8.4 retain their existing package contents.

This is an unsigned Windows x64 beta. See the [redistribution review](docs/REDISTRIBUTION.md) before sharing builds.

## 0.1.0-beta.2 — local milestone

- Added a prompt for files requiring Studio. Installing or enabling Studio retries the files that were skipped for that reason.
- Updated Office output options when a suitable provider becomes available. Preserved checked rows and single-category queues.

## 0.1.0-beta.1 — local milestone

- Added local `.prex` installation, drag and drop, package checks, enable, disable and uninstall in the Expansion Center.
- Kept support for earlier expansion ZIPs through the file picker.

## Alpha milestones

- Built the Windows converter for images, media, documents, PDF, archives and data, with optional Office and Studio engines.
- Added checked batch selection, progress, cancellation, adaptive image processing and streaming table conversions.
