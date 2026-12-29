# Windows compatibility and acceptance

The RC7 portable package targets **Windows 10 and Windows 11 on x64**. The reference kit is Qt 6.12.1 with MSVC 2022. The [Qt 6.12 platform matrix](https://doc.qt.io/qt-6/windows.html) starts Windows 10 x64 at version 1809 and also lists Windows 11 x64. Qt marks 6.12 as its final line supporting Windows 10. This defines the dependency baseline. It does not establish that every codec and optional extension runs on every Windows edition.

The portable ZIP carries the five app-local VC143 DLLs listed in the [runtime inventory](../THIRD_PARTY_NOTICES.md). The [Microsoft runtime guidance](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist?view=msvc-170) requires a runtime at least as recent as the build tools. Preserve the whole extracted folder. The core needs no separate Qt installation and does not need an installed office suite for its non-Office conversions.

Built-in office conversion requires a compatible, installed Windows desktop application for each requested document type. Check the [provider list](EXPANSIONS.md#office-providers). No office suite or installer ships with Proteus.

Use a Windows installation receiving the appropriate maintenance updates. See Microsoft's [Windows 10 servicing status](https://learn.microsoft.com/en-us/windows/release-health/release-information) and [Windows 11 release information](https://learn.microsoft.com/en-us/windows/release-health/windows11-release-information). Native ARM64, x86, Windows Server and emulation are outside this test matrix.

## Current evidence

| Environment | Evidence | Remaining check |
| --- | --- | --- |
| Windows 10 Pro x64, build 19045.6466 | RC1 entry-point and packaging preflight passed in Windows PowerShell 5.1 and PowerShell 7.7.0 on the development machine. Qt 6.12.1 and VC143 14.44.35211.0 were present in the package. | Repeat on an independent installation without development tools. |
| RC7, Windows 10 x64 development PC | Check the portable archive with both Windows PowerShell 5.1 and PowerShell 7. Use its SHA-256 in the test report. | Check a clean installation separately. |
| Clean Windows 10 x64 | Pending | Record exact build, ZIP digest and checklist result. |
| Clean Windows 11 x64 | Pending | Record exact build, ZIP digest and checklist result. |

Both shell versions checked the same rebuilt RC1 package with 42 x64 binaries. The check used temporary settings. Separate negative tests rejected a mismatched digest, a missing local CRT DLL, an out-of-folder ZIP entry, a pre-RC1 version and an existing report path. Record the final release ZIP's own result separately after packaging. A restricted process environment cannot substitute for a fresh Windows installation.

The earlier RC1 reference build also passed a static import check on this machine. The inventory covered 238 Windows binaries across the core (42), Office (182) and Studio (14). The dependency check followed 17 entry points. This does not exercise plugins loaded on demand or predict which optional system components are installed on other machines.

## Run the offline package check

Use a normal desktop session and the **64-bit** Windows PowerShell 5.1 or PowerShell 7. Copy `TestPortable.ps1`, the core ZIP and `SHA256SUMS.txt` from the matching release into one writable folder. The script is a separate release file and is also available under `tools/` in the source tree. Only run a package and script from a trusted source. Compare the checksums with an independently trusted copy. Checksums on their own do not authenticate the publisher.

Run the following in that folder. Each new report needs an unused name. The script runs locally and requires no compiler, administrator rights, package manager or network.

```powershell
$name = 'Proteus-v0.1.0-rc.7-win-x64.zip'
$match = @(Get-Content .\SHA256SUMS.txt | Where-Object { $_.EndsWith("  $name") })
if ($match.Count -ne 1) { throw 'Expected exactly one matching core checksum.' }
$digest = ($match[0] -split '  ', 2)[0]
.\TestPortable.ps1 -Archive $name -ExpectedVersion '0.1.0-rc.7' -ExpectedSha256 $digest -Report .\portable-check.json
```

A success report includes the Windows build and edition, shell and runtime versions, ZIP hash, executable count and checks performed. It deliberately omits personal paths and computer names. A failure raises an error before writing a success report. If using the source repository, call `.\tools\TestPortable.ps1` instead. The digest comparison is optional for local development. Keep it enabled for acceptance.

The check uses an isolated temporary directory containing Chinese characters and spaces. Its child processes start with only Windows system directories on PATH, plus the package root for workers sharing the core runtime. It checks the Qt imports `icuuc.dll`, `d3d11.dll` and `d3d12.dll` in the Windows system directory. It also checks app-local DLL presence and x64 machine types even if another runtime is installed. It then exercises the following operations.

- The PDF helper reads a generated one-page document. The archive helper repacks a synthetic ZIP to TAR and checks the result.
- FFmpeg encodes a short WebM test pattern with VP9 video and silent Opus audio. FFprobe verifies both streams.
- The built-in Office helper rejects invalid arguments without starting an office application. Test real conversions separately.
- The GUI runs the real Qt event loop with a hidden main window. It loads both Chinese catalogs and English, then writes and reads PNG, JPEG, WebP and TIFF images using the rendered window. The self-test process alone receives `PROTEUS_PORTABLE_TEST=1` and uses a temporary settings file. It bypasses existing profiles and exits automatically. Leave the variable unset in normal sessions.

Exit codes 20–23 for the GUI identify an unavailable temporary profile, a language or settings failure, an empty render and an image round-trip failure respectively. A missing plugin or DLL can cause startup to fail before the GUI check begins. Start again from the original ZIP and preserve the error text. Avoid copying individual DLLs from another installation.

## Clean-system checklist

On **each** target OS, start from a clean x64 user profile with no Qt SDK, build tools or third-party codec pack. Record pre-existing runtimes and Office installations. Use the same ZIP digest throughout. Keep a local copy of the report and record manual observations separately.

1. Run the automated check above. Extract the same ZIP to a fresh writable directory with spaces and Chinese characters. Launch `Proteus.exe` using Explorer. Confirm all three UI languages and persistence after a normal restart.
2. At 100%, 150% and 200% display scaling, inspect the main window and Expansion Center. Ensure the installation prompt, progress bar and action buttons remain visible.
3. Check a mixed-category import, an unknown suffix, removal by checkbox and a PNG-to-JPEG batch. Include a same-format copy, an existing destination name and cancellation of a larger job. Verify original files remain intact.
4. Convert a short audio and video file. Render a PDF page, extract a ZIP and convert a small CSV to JSON. Confirm outputs open independently and that declined or canceled operations leave no published partial files.
5. Without an office provider, verify that a DOCX can only be copied. Confirm that PDF and built-in data tools still work. With a compatible local application and no expansions installed, verify DOCX to PDF. Repeat for spreadsheets and slides with the corresponding applications. Preserve open documents.
6. With Studio absent, import a supported RAW file. Install the matching Studio expansion, check automatic re-import and convert to JPEG. Disable, re-enable and uninstall the test expansions. Verify the core remains usable without either expansion.

Use synthetic or authorized test data. Report OS build, exact archive and expansion versions, hashes, shell, display scale, checks completed, failures and any skipped steps. Keep raw diagnostics with private paths outside the source repository.
