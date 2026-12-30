<h1 align="center">
  <img src="resources/icons/proteus.png" width="104" height="104" alt="Proteus logo"><br>
  Proteus
</h1>

**Windows x64 · v0.1.0-rc.7** · English · [简体中文](README.zh-CN.md)

Originally created by **[Eli-Lyo](https://github.com/Eli-Lyo)**. The official app, expansions and updates will always be free of charge. Proteus permits commercial use, modification and paid redistribution under GPL-3.0-only. Read the [attribution terms](AUTHORS.md) and [RC7 review](docs/RC7-REVIEW.zh-CN.md). We publish the source and build instructions for every release.

Proteus is a tribute to the open collaboration Linus Torvalds inspired through Linux.

Proteus is a portable file converter that runs offline. Convert a batch of photos, transcode audio or video, split a PDF, unpack archives or turn CSV into JSON without sending files to a server. Use your installed desktop applications to convert office documents.

[Choose a download](#choose-a-download) · [Format guide](docs/FORMATS.md) · [Expansion Center](docs/EXPANSIONS.md) · [Windows checks](docs/COMPATIBILITY.md) · [Build from source](docs/BUILD.md)

![Converting eight images to WebP with Studio enabled. Six of eight images have finished.](docs/screenshots/main.png)

## Choose a download

Start with the **Windows ZIP** from the matching release. Extract the entire archive to a writable folder and open `Proteus.exe`. Keep the DLLs and subfolders beside it. The source archive is for developers.

| File | Purpose |
| --- | --- |
| [`Proteus-v0.1.0-rc.7-win-x64.zip`](https://github.com/Eli-Lyo/Proteus/releases/download/v0.1.0-rc.7/Proteus-v0.1.0-rc.7-win-x64.zip) | **Core.** Includes media, PDF, archive, data and [office document conversion](docs/FORMATS.md#office-documents). |
| [`Proteus-Studio-1.2.0.prex`](https://github.com/Eli-Lyo/Proteus/releases/download/v0.1.0-rc.7/Proteus-Studio-1.2.0.prex) | **Optional.** Adds RAW development, DNG export for eligible cameras, HDR, professional audio and video, animation, subtitles, vectors, fonts and LUTs. |

Open **Settings → Third-party licenses…** to search the offline notices. See the [Chinese license guide](docs/LICENSING.zh-CN.md) for conditions and review status.

Open **Settings → Office conversion…** to check available applications. Office conversion requires the matching desktop application (Word, Excel, PowerPoint or LibreOffice). Remove retired Office expansions in **Expansions**. You can still copy files in their original format and use PDF and data tools without Office. Clean Windows 10 and 11 installations still need testing.

RC7 is unsigned. See the [offline test instructions](docs/COMPATIBILITY.md#run-the-offline-package-check). Install Studio 1.2.0 after removing any older Studio version in Expansions.

**Media limits in this test build.** H.264, H.265/HEVC, AAC and HEIC conversion is unavailable, including files containing those tracks in MP4, MOV, MKV or M4A. An extension alone cannot identify the tracks. Prefer WebM for video. MP4 uses VP9 + Opus with limited player compatibility, MOV uses MJPEG + PCM and M4A uses ALAC. No extra system codec changes these limits.

Compare the downloaded files with `SHA256SUMS.txt`. To add an expansion, drop one intact `.prex` file on the main window and confirm **Install**. You can also use **Expansions → Install from file…**. [View the installation guide](docs/EXPANSIONS.md#install-a-package).

## Convert a batch

1. Drag local files into the window or press **Ctrl+O**. Proteus detects the category. If the files span several categories, choose one for this batch.
2. Check the rows you want. **Convert to** lists outputs that work for every checked file. To try the example above, check JPEG and PNG images together and choose WebP. The DNG in the screenshot requires Studio.
3. Choose an existing output folder and press **Ctrl+Enter**. Follow the progress bar, then select **Open folder**.

Proteus keeps the originals and numbers conflicting output names. If you include a WebP in this batch, the default settings copy it to the output folder without re-encoding. **Remove checked** and **Delete** remove the checked rows from the queue and keep the files on disk.

Use **Settings → Language** to switch between English, 简体中文 and 繁體中文.

## Project

- [Formats, limits and output behavior](docs/FORMATS.md) · [Performance](docs/PERFORMANCE.md) · [中文使用手册](docs/Proteus%20使用手册.txt)
- [Changelog](CHANGELOG.md) · [Building with C++20 and Qt 6](docs/BUILD.md) · [Contributing](CONTRIBUTING.md) · [Security](SECURITY.md)

You can study, modify, fork and redistribute Proteus under [GPL-3.0-only](LICENSE). Keep the original creator's credit and clearly identify your own changes. See [attribution and origin](AUTHORS.md) for the section 7 terms on marked files. Third-party components retain their [own licenses](THIRD_PARTY_NOTICES.md). Read the [redistribution guide](docs/REDISTRIBUTION.md) before sharing a build.
