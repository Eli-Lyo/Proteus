# Installing Studio and checking local office applications

[Proteus](../README.md) · [Supported formats](FORMATS.md) · [简体中文使用手册](Proteus%20使用手册.txt)

Each copy of Proteus manages its own Studio installation. **Expansions** on the menu bar opens the Expansion Center. Installation works offline. The app never downloads packages or checks for updates.

## Choose a package

| Package for RC7 | Download | Installed | When to use it |
| --- | ---: | ---: | --- |
| `Proteus-Studio-1.2.0.prex` | 12.3 MiB | 31.4 MiB | [Camera RAW, DNG, HDR, design files](FORMATS.md#professional-imaging), [audio and video](FORMATS.md#pro-audio), animations, subtitles, vectors, fonts and LUTs |

PDF, data tools and office integration are part of the core. [Office conversion](FORMATS.md#office-documents) depends on local desktop software.

## Install a package

1. Obtain a compatible `.prex` file from the same release as the application. Leave the package intact. Keep it outside the app's `extensions` directory.
2. Wait for any import or conversion to finish. Choose **Expansions → Install from file…** and select the package. Selecting a compatible file in this dialog starts installation.
3. Alternatively, drop **one** `.prex` file on the main window or the Expansion Center. Check the detected name and click **Install** on the matching row. If you drop a package alongside ordinary files, the package is skipped.
4. Wait for verification to finish. You can cancel during installation. When the expansion is enabled, close the center if it is still open.

Proteus checks the package version, architecture, file list, sizes and SHA-256 digest of the contents. It installs verified files under `extensions/studio/` beside `Proteus.exe`. Select a writable application folder with enough free space.

**Older packages.** RC7 accepts Studio 1.2.0. Studio 1.0.0 through 1.1.0 cannot be installed or run. Remove an old installation using the Expansion Center, then install the current package. An altered folder must be checked manually.

## Resume a batch

**Studio.** Suppose you drop two JPEGs and a DNG. If Studio is missing, the JPEGs enter the queue and Proteus offers to install or enable Studio. Follow that prompt to retry the DNG when the center closes. Existing rows and their checkboxes stay as they were. Files from other categories stay excluded. If you select **Not now** or start another import, you can add the skipped file again later.

## Moving from the old Office package

Proteus no longer installs or runs Office 26.8.4 or 1.0.0. If an old installation remains, you can uninstall it from the Expansion Center. Removal checks its contents and leaves local applications untouched. No replacement expansion is required.

## Office providers

**Settings → Office conversion…** lists local providers for documents, spreadsheets and presentations. Closing the dialog refreshes the target list. For each document, Proteus tries compatible programs in this order.

1. Microsoft Word, Excel or PowerPoint for Windows, detected independently through Windows COM registration. Proteus skips an application already running in your session to avoid taking over open documents. Activation and local policy can prevent automation even if the application is detected.
2. A local LibreOffice installation, detected through Windows registration or the standard Program Files directories. Proteus looks for `soffice.com` and `soffice.bin`.

If a provider fails or produces invalid output, the next available provider gets its own temporary directory. Cancellation and detected password protection stop the attempt. Hover over a successful row to see which provider produced the result.

## Disable, remove or replace an expansion

- **Disable** keeps the files in a sibling folder with the `.disabled` suffix. **Enable** restores the folder.
- **Uninstall…** asks for confirmation and checks the installed files before removing them. Your original package, source files, results and system applications stay in place.
- To change versions, keep the old installer, uninstall the expansion and install the compatible replacement. Proteus leaves older standalone professional packages untouched.

If you see **Check installation folder**, look for changed or unexpected files. The app refuses to remove installations containing extra files, links or modified content. Inspect the displayed directory, back up personal files and close programs using the expansion before retrying. Keep version folders separate.

If a package fails verification, check that the app and expansion versions belong together and compare the package hash with the release checksum. Developers who rebuild Studio should follow the [build guide](BUILD.md) to pair the new package with the application.
