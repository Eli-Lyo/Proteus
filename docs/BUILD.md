# Building Proteus on Windows

[English](../README.md) · [简体中文](../README.zh-CN.md)

## Build the core

Use a short, writable path on a local drive. The media recipes run Unix build tools and pass compiler flags through a shell. Use a path without spaces for the checkout and caches. Start an **x64 Visual Studio 2022 Developer PowerShell** in the repository root.

| Requirement | What to install |
| --- | --- |
| Compiler | MSVC 2022 x64 with the Desktop development with C++ workload, Windows SDK and VC143 x64 redistributable files for packaging |
| Build tools | CMake 3.25 or newer, Ninja, Windows tar, Git for Windows including Bash, Perl and GNU patch. Make the tools available in this shell. |
| Qt | Shared Qt 6.12.1 for MSVC 2022 x64. Include Widgets, Concurrent, Test, LinguistTools, SVG, Qt Image Formats, the English tools and both Chinese Qt Base translation catalogs. Packaging uses the module SBOMs supplied with this kit. |

Point `Qt6_ROOT` at the kit directory containing `bin\windeployqt.exe` and `lib\cmake\Qt6`. The public script configures the shared preset, compiles, deploys Qt and runs CTest. A clean first build can take several minutes. Use the same Qt kit for both configurations.

```powershell
$env:Qt6_ROOT = Read-Host 'Path to the Qt MSVC kit'
.\tools\Build.ps1 -Configuration Release
.\build\msvc-x64\Release\Proteus.exe
```

Run `.\tools\Build.ps1 -Configuration Debug` for a debug build. The default parallel build limit is four Ninja jobs. Pass `-Parallel 2` on smaller machines. Some codec recipes also use their own worker pools. Use `-SkipTests` only for intermediate builds.

The desktop application runs offline. **Building** may fetch missing, hash-pinned source archives, binary SDKs and tools. A normal build does not need an office suite or Studio SDK. Prepopulate `build/codec-cache` and `build/tool-cache` to rebuild without downloading dependencies. Alternatively pass absolute directories to `-CodecCache` and `-ToolCache`. Change build trees when switching compilers or Qt kits. Preserve the caches outside those trees.

### Manual equivalent

For an incremental build with Qt on the current process PATH, use the following commands. Keep the same console code page for CMake and Ninja. The script above also runs `windeployqt` with deployment flags for the portable package.

```powershell
chcp.com 65001
$env:Path = "$env:Qt6_ROOT\bin;$env:Path"
cmake --preset msvc-x64 "-DQt6_DIR=$env:Qt6_ROOT\lib\cmake\Qt6"
cmake --build --preset msvc-release --parallel 4
ctest --preset msvc-release --output-on-failure
```

Pass `-DENGINEER_CODEC_CACHE=...` and `-DENGINEER_TOOL_CACHE=...` on the configure line for custom caches. To omit tests in a separate build, configure with `-DBUILD_TESTING=OFF` and omit CTest. In Qt Creator open `CMakeLists.txt` with the MSVC x64 kit. Run `engineer_app` and edit `src/ui/windows/MainWindow.ui` in Designer.

## Where to make changes

| Location | Contents |
| --- | --- |
| `src/app`, `src/core` | Entry point, import, format classification, scheduling, output policies |
| `src/engines`, `src/platform` | Readers, converters, validation, Windows processes, package verification |
| `src/ui`, `resources`, `translations` | Qt widgets, icons, version resources, translation catalogs |
| `tools`, `cmake`, `third_party` | Helper executables, dependency pins, package recipes, notices |
| `tests` | CTest suites, synthetic samples and test helpers |
| `build/msvc-x64` | Generated files, configuration-specific binaries, optional extensions and packages |
| `logs/tests` | Local CTest logs for each configuration |

`cmake/BuildImageCodecs.cmake` prepares shared decoders. `cmake/BuildFFmpeg.cmake` builds FFmpeg with networking disabled using the pinned GCC 15.2.0 archive. Both media builds verify 23 toolchain files and compile GNU libiconv with `cmake/BuildMediaIconv.cmake` and Git for Windows patch.exe. The staging directory is disposable. No system MinGW installation is needed. `cmake/PrepareEngines.cmake` handles PDFium and miniz. `tools/archive/Build.cmake` prepares libarchive. The data and Studio recipes are listed in the [redistribution guide](REDISTRIBUTION.md).

## Build or test expansions

The normal core build compiles `tools/OfficeWorker.cpp` into `tools/office/engineer_office.exe` and generates a per-configuration SHA-256 header for the host. The LibreOffice filters are compiled into `DocumentEngine.cpp`. No installed office suite is needed to build. Studio is optional and uses its own workers.

```powershell
cmake --build --preset msvc-release --target engineer_studio_extension
$packages = 'build\msvc-x64\extensions'
$env:ENGINEER_STUDIO_TEST_ZIP = (Resolve-Path "$packages\studio\Proteus-Studio-1.2.0.prex").Path
.\tools\Build.ps1 -Configuration Release
```

The last step **reconfigures and rebuilds the host**. Studio package contents determine the installer receipt. A local `build/msvc-x64/studio/StudioRelease.h` takes priority. For a new release check the generated receipt against the tested package, copy it to `cmake/StudioRelease.h` and repeat installation tests from a new checkout without a generated receipt. Keep `cmake/StudioLegacy.h`, `cmake/StudioLegacy101.h`, `cmake/StudioLegacy102.h`, `cmake/StudioLegacy103.h` and `cmake/StudioLegacy104.h` for backward compatibility. Updating a notice inside an expansion changes the receipt.

### Rebuild Studio with a modified LibRaw

Use a separate working tree, the same build prerequisites and the complete LibRaw 0.22.3 distribution from the dependency cache. Extract it to a writable directory and make your changes there. Set `$raw` to the directory containing `src/libraw_c_api.cpp` and `libraw/libraw.h`. These commands use the default caches.

```powershell
$raw = (Resolve-Path .\LibRaw-0.22.3).Path
cmake --preset msvc-x64 "-DQt6_DIR=$env:Qt6_ROOT\lib\cmake\Qt6" "-DPROTEUS_LIBRAW_SOURCE:PATH=$raw" -DBUILD_TESTING=ON
cmake --build --preset msvc-release --target engineer_studio_extension --parallel 4
$env:ENGINEER_STUDIO_TEST_ZIP = (Resolve-Path .\build\msvc-x64\extensions\studio\Proteus-Studio-1.2.0-local.prex).Path
.\tools\Build.ps1 -Configuration Release
```

The final command reconfigures the host with `studio-local/StudioRelease.h` and exercises the matching package. Use the locally rebuilt host and a separate empty extensions directory. After changing the library, repeat both builds. No signing key is needed. Replacing a DLL inside an existing package invalidates its receipt. The official export script excludes local builds. To switch back, clear the test path and configure with `-DPROTEUS_LIBRAW_SOURCE:PATH=`, then rebuild the host. Keep the full source, changes, notices and rebuild instructions with any distributed variant.

## Test coverage

CTest registers 20 suites. A passing default run can include skipped optional cases. Review `build/msvc-x64/Testing/Temporary/LastTest.log` for `SKIP` and run with the appropriate packages when changing an integration.

- `ENGINEER_STUDIO_TEST_ZIP` accepts the matching Studio `.prex` file. `ENGINEER_LEGACY_STUDIO_ZIP` enables the original 1.0.0 ZIP checks. Set `ENGINEER_STUDIO_101_ZIP` to an unmodified Studio 1.0.1 package to exercise that separate receipt. Use `ENGINEER_STUDIO_102_ZIP` for 1.0.2, `ENGINEER_STUDIO_103_ZIP` for 1.0.3, `ENGINEER_STUDIO_104_ZIP` for 1.0.4 and `ENGINEER_STUDIO_105_ZIP` for 1.0.5. Use `ENGINEER_STUDIO_110_ZIP` for 1.1.0. These fixtures exercise rejection and verified removal of retired packages. Set `ENGINEER_UNTRUSTED_STUDIO_ZIP` to the locally modified package to test rejection by a standard host.
- For integration tests, close the relevant applications and set `ENGINEER_TEST_LOCAL_OFFICE=1` in a dedicated test session. Alternatively set `ENGINEER_TEST_LIBREOFFICE_PROGRAM` to an isolated LibreOffice `program` directory to test it alone. No expansion directory is needed. By default, tests isolate all installed office suites. Optional historical fixtures `ENGINEER_OFFICE_TEST_ZIP` (1.0.0) and `ENGINEER_LEGACY_OFFICE_ZIP` (26.8.4) test rejection of retired packages and safe removal of an existing connector.
- `ENGINEER_PRO_SAMPLES` accepts a semicolon-delimited list of local camera files. Keep personal fixtures outside the repository or in `tests/fixtures/private`.
- `ctest --preset msvc-release -R 'ui\.|i18n\.|document\.install'` runs the UI, catalogs and installer subset. Run `cmake --build --preset msvc-debug --target update_translations` after editing translatable strings and review both catalogs.

The committed DNG and two one-slide ODP fixtures can be checked with `python tools/GenerateFixtures.py`. Use `--write` to regenerate them. This does not require a camera, office suite or network.

### Relink the media libraries

Use a separate checkout. Extract the matching dependency ZIP under `build`. For a modified libiconv, apply your diff in `cmake/BuildMediaIconv.cmake` immediately after the three pinned patches and before configure. For LAME or mpg123, unpack the matching MSYS2 source archive from `build/tool-cache/distribution`, keep its PKGBUILD and patches, and build your changes for MINGW64 using the matching MSYS2 package recipe. To select your package, place it in `build/tool-cache/ffmpeg` in the separate tree and update the corresponding `mingw_package` filename and SHA-256 in both media recipes. Both engines copy libmp3lame.a and libmpg123.a into their own staging areas.

Build `engineer_ffmpeg_sdk` and `engineer_pro_video_sdk`, then `engineer_studio_extension`, and reconfigure and rebuild the host as for LibRaw. Check `engines/link-maps` and `studio/media/link-maps` for the selected archive members. Use your matching host, notices and locally generated expansion receipt. Mark a distributed derivative and refresh all source, digest and review records. The official review expects the unmodified inputs.

## Prepare a local release

Use the Markdown files in this source tree for RC7.

Use Python 3.11 or later for the offline checks in `tools/ReviewRelease.py`. Supply `-Python` to select the interpreter. Keep the build’s private `engines/link-maps` and `studio/media/link-maps` folders. The release directory includes `Proteus.cdx.json`, `media-links.tsv` and the Studio package.

The application embeds the GPL text and [author notice](../AUTHORS.md) for offline reading in **Settings → About Proteus**. The portable ZIP also carries both files. Keep them with the source, the expansion downloads and the third-party notices. If you change an embedded notice, rebuild before packaging.

1. Build and test both configurations. In Release test the exact Studio package and, where available, the previous Studio ZIP. Review [third-party requirements](REDISTRIBUTION.md).
2. Use `.\tools\PackageRelease.ps1` to create just the Windows ZIP in `build/msvc-x64/packages`. This reads `VCToolsRedistDir`, the reviewed `tools/PortableFiles.txt` inventory and four Qt SBOMs. Keep the inventory current when changing runtime dependencies.
3. With a clean committed worktree and the Studio package in its standard folder, run `.\tools\PrepareRelease.ps1 -IncludeUpstream`. It creates a new `dist/Proteus-v0.1.0-rc.7` directory with the Windows ZIP, matching Git source archive, Studio, manual, partial dependency sources, revision and checksums. Use `-Destination` for a new directory on subsequent runs. Pass the same cache arguments as the build for nondefault caches. Collect [the upstream sources](UPSTREAM.tsv) in `build/tool-cache/distribution` before running this step. See [the RC7 report](RC7-REVIEW.zh-CN.md).
4. Test a fresh extraction on Windows 10 and 11 without a Qt or compiler installation. Check input and output with non-ASCII paths, language switching, expansion lifecycle, progress and cancellation. Compare hashes after any signing or repackaging. Record exceptions before publishing.

For an isolated release build use a short neutral working directory. Pass `-BuildDirectory <absolute-path-to-build\msvc-x64>` to the packaging scripts. The release script compares the external source inputs to HEAD and expects the Studio file below the selected build directory. It checks for local path markers, then [tests the actual portable ZIP](COMPATIBILITY.md) before writing the checksum list.

The preparation script runs the Release installer suite against the staged expansion files. It requires a test-enabled build. The scripts never create a tag, push commits or publish assets. The cached dependency archive alone is insufficient for public redistribution.

The compiler can embed source locations or build flags in third-party libraries. Use a neutral path on a dedicated build machine for public binaries. Scan all final assets for private paths, including those inside expansion archives.

## Manual CI check

The [Windows workflow example](examples/windows-build.yml) is inactive. To enable manual builds in your own repository, copy it to `.github/workflows/build.yml` and commit it on the default branch. It uses a hosted Windows 2022 runner, installs the pinned Qt kit and runs the Release build and default tests. Select a trusted revision or enter the full SHA of a reviewed commit. The hosted run does not include private fixtures or external expansion packages and has no publishing step.
