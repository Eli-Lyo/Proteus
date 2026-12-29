# Formats and conversion options

[Proteus](../README.md) · [Expansion guide](EXPANSIONS.md) · [简体中文使用手册](Proteus%20使用手册.txt)

Only the **checked** rows determine the target list. If a target disappears, check one file at a time to find the input that limits your choices. For instance, adding a presentation to a spreadsheet batch can leave PDF as the only common output.

| Available with | Topics |
| --- | --- |
| Core | [Images](#images) · [PDF tools](#pdf-tools) · [Audio and video](#audio-and-video) · [Archives](#archives) · [Data and text](#data-and-text) |
| Core and a local desktop application | [Documents, spreadsheets and presentations](#office-documents) |
| Studio | [Professional imaging and RAW](#professional-imaging) · [HDR](#hdr-imaging) · [Fonts](#fonts) · [Color and LUTs](#color-and-luts) · [Pro Audio](#pro-audio) · [Pro Video, animation and subtitles](#pro-video) · [Vector graphics](#vector-graphics) |

Use files from trusted sources. A recognized extension lets the app inspect the file. Successful conversion also depends on the content, codec and available resources. Verify a representative output before converting a large collection.

## Import files

1. Use **Add files…**, **Ctrl+O**, or drop local files from Explorer. The file picker opens with all supported formats. Category filters include known Studio inputs so the installer can be offered when needed.
2. Proteus classifies files by extension, ignoring case. Studio can classify animated GIF, PNG and WebP files as video. Compound extensions such as `.tar.gz` are recognized first. A single category is automatic. A mixed selection opens **Choose one category** with counts for the recognized categories. Confirm one choice to inspect only those files. The rest appear under **Details**. Canceling the dialog leaves the queue unchanged.
3. A nonempty list holds one category. To switch with a single-category selection, use **Clear list** first. For a mixed selection the dialog defaults to the current category when present. Choosing another category shows **Replace list and import**. Replacement takes effect only after the first new file passes inspection.
4. Unknown or missing suffixes, folders, remote URLs and unsupported contents are rejected. The **All files** picker filter does not bypass the checks. An existing file ID, including a Windows hard link, is added once. Distinct files with identical names or contents are allowed.
5. Review the format, dimensions, duration or document type, file size and status. Hover over a row for its path and additional information. Sorting also sets the page order for merged outputs. Newly imported files start checked.
6. Checkboxes determine inclusion. **Remove checked** and **Delete** remove all checked rows independently of row highlighting. **Clear list** empties the queue. These commands leave disk files untouched. The queue is discarded on exit.
7. **Cancel import** keeps rows already received. Open **Details** for reasons and paths of skipped files and duplicates.

## Convert checked files

Select a target and an existing output directory, then click **Convert** or press **Ctrl+Enter**. The list of targets follows the checked files. A merge creates one shared file. Archive extraction, page rendering and splitting create a folder per input. Other operations create a separate output file per input.

A matching target copies the source bytes, including metadata, unless you request processing such as a specific bit depth, codec, sample rate, HDR exposure, LUT, text encoding or line ending. A matching extension such as `.JPEG` or `.m4v` is retained. If the output filename already identifies the original, **Already in folder** avoids a duplicate. Otherwise an occupied filename produces a numbered name such as `photo (1).jpg`. The app keeps existing files and remembers the folder after a successful item.

The worker rechecks file identity, size and modification time. It writes to a unique temporary file or private staging directory in the destination folder. It compares copies byte for byte, checks encoded images, probes and decodes a short segment of converted media, and reopens converted documents. The final same-volume rename refuses to replace an existing file, including one created during conversion.

The progress row shows the number of processed files, overall progress and elapsed time. An activity animation runs until the first measurable update. Each checked file has equal weight. [Progress within a file](PERFORMANCE.md#what-the-progress-bar-measures) depends on the operation. **Cancel** keeps previously completed files. Hover over a row for the result, elapsed time and saved path or error. **Open folder** opens the destination. Remove and re-add a source after editing it.

To switch between English, 简体中文 and 繁體中文, use **Settings → Language** or the globe button. Proteus stores the language and last successful output folder in `settings.ini` in its per-user app configuration directory.

## Core formats

### Images

| Input | Extensions | Reader |
| --- | --- | --- |
| JPEG | `.jpeg`, `.jpg` | Qt JPEG |
| PNG | `.png` | Qt PNG |
| GIF | `.gif` | Qt GIF, single frame |
| BMP | `.bmp` | Qt BMP |
| WebP | `.webp` | Qt WebP |
| AVIF | `.avif` | libheif with libaom |
| HEIF | `.heif` | Uncompressed images. HEVC images and `.heic` are unsupported. |
| JPEG XL | `.jxl` | libjxl decoder, raw codestream and container |
| TIFF | `.tif`, `.tiff` | Qt TIFF, single-page classic TIFF |
| ICO | `.ico` | Qt ICO, largest pixel area with bit depth used to break ties |

Within the image category, the reader checks the signature and detects the format. A PNG with a known image extension such as `.jpg` is identified as PNG and marked **Extension mismatch**. Conversion applies orientation once, and a copied file with a mismatching image extension receives the correct target suffix.

The still image reader checks structural metadata and rejects known animations, image collections, MPF JPEGs and incomplete headers. Some damage in compressed pixels may be discovered only during a full decode. Unsupported HEIF codecs and generic compression wrappers are excluded. Folder and remote URL imports are excluded. Current per-image limits are 512 MiB of encoded data and 67,108,864 pixels. Individual readers can impose tighter resource limits.

| Output | Defaults for conversion from another format |
| --- | --- |
| JPEG (`.jpg`) | Quality 90, white background for transparent pixels |
| PNG (`.png`) | Lossless with [adaptive compression](PERFORMANCE.md#png-compression), supports transparency |
| WebP (`.webp`) | Qt WebP defaults, supports transparency |
| BMP (`.bmp`) | White background for transparent pixels |
| TIFF (`.tif`) | One page, supports transparency |
| ICO (`.ico`) | One file containing 16, 32, 48 and 256 px PNG icons. Each image is scaled proportionally and centered on a transparent square. |

Basic image encoders choose settings automatically. See [PDF tools](#pdf-tools) for image-to-PDF options. Studio enables multipage TIFF, BigTIFF, floating-point files and supported animations. Configurable compression and resizing, folder import and a persistent queue are outside this milestone. Conversions may discard metadata and profiles.

### PDF tools

Image and PDF operations use the bundled PDFium helper and work offline without Office. Import just one category at a time. An image and a PDF cannot be merged in the same batch.

| Checked inputs | Choice | Result |
| --- | --- | --- |
| Images | PDF per image | One PDF per image. Transparent areas are placed on white. |
| Two or more images or two or more PDFs | Merge into PDF | One new PDF in the order shown. Click the column headings to sort before starting. All checked rows point to the same result. |
| PDFs | PNG or JPEG | A folder of page images per PDF, with original page numbers. |
| PDFs | Split PDF | One PDF per selected page in a new folder. |
| PDFs | Extract PDF pages | A new PDF containing the selected pages from each original. |
| PDFs | TXT or PDF | Extract existing text or copy the source PDF unchanged. |

Enter an ascending, non-overlapping page list such as `1, 3-5`, or leave the field empty for all pages. The same selection applies to each checked PDF. The resolution control (36–600 DPI, initially 150) sets the size of rendered pages or the physical size of each image in a PDF. A document can have up to 10,000 pages. The limits are 256 MiB per PDF, 67,108,864 pixels per rendered page and 67,108,864 input pixels per combined image PDF. A job that fails validation publishes no partial page folder. Rebuilt PDFs may omit document-level metadata, outlines, forms and signatures. Keep the originals.

### Audio and video

| Category | Accepted extensions | Targets |
| --- | --- | --- |
| Audio | `.mp3`, `.wav`, `.flac`, `.m4a`, `.ogg`, `.opus` | MP3, WAV, FLAC, ALAC (M4A), OGG, Opus |
| Video | `.mp4`, `.m4v`, `.mov`, `.mkv`, `.webm`, `.avi`, `.flv` | WebM, MKV, MP4, MOV, AVI |

`ffmpeg.exe` and `ffprobe.exe` run as separate processes and share one set of codec and container DLLs. Keep the DLLs with both executables. The app checks the local files before launching either helper. Media conversion works offline without a system FFmpeg installation or an extension.

FFprobe reads container and stream information using the selected demuxer. Files must have the expected audio or video streams. Playlists and streaming URLs are excluded. Files with more than 64 streams, over 32 audio channels, a sampling rate above 768 kHz or a primary frame area above 8192 × 4320 are rejected. The container extension alone cannot guarantee that a particular codec or damaged stream is decodable.

- Audio encoders produce MP3 at 192 kbps, 16-bit PCM WAV, FLAC, ALAC in M4A, Vorbis in OGG and Opus at 128 kbps. Multichannel audio may be mixed down to stereo.
- WebM, MKV and MP4 use VP9 and Opus. MP4 support varies between players. MOV uses MJPEG and PCM. AVI uses MJPEG and MP3. Silent input stays silent. AVC/H.264, HEVC/H.265 and AAC tracks cannot be converted even if the file extension is accepted.
- Re-encoding uses the first non-cover video and first audio track where applicable. Additional streams, cover art, subtitles, attachments and chapters are omitted. Matching files are copied in full. Audio extraction from video is outside this batch model.

### Archives

The archive category recognizes ZIP, 7Z, TAR, TAR.GZ/TGZ, TAR.XZ/TXZ, RAR, GZ and XZ. Choose **Extract to folder** to unpack each checked archive beneath its own new directory, or select a target for repacking. The five archive targets are ZIP, 7Z, TAR, TAR.GZ and TAR.XZ. GZIP and XZ are available when every checked source contains a single regular file at its root. RAR is input-only. For a matching target the application copies the archive unchanged.

This is archive-to-archive conversion and extraction. The picker still rejects ordinary folders, unknown suffixes and mixed input categories. No standalone archiver is needed. The isolated helper rejects encrypted or multipart archives, unsafe names, links and duplicate paths. The limits per archive are 4 GiB of input, 8 GiB expanded, 20,000 entries and 64 directory levels. The worker checks decoded file contents before publishing. Repacking can change timestamps, permissions and compression. Keep extracted content from untrusted sources closed.

### Data and text

Use the regular file picker or drag and drop. CSV can join a spreadsheet queue or a data queue. A CSV on its own offers both sets of applicable targets. Adding CSV together with JSON or another data format requires no category selection. Mixed unrelated files still use the single-category dialog. Only checked files determine the available targets.

| Format | Import and export scope |
| --- | --- |
| CSV, TSV | Comma or tab separator with double-quoted fields, doubled quotes and embedded line breaks. The first row supplies unique nonblank column names. At least one equal-width data row is required. CSV with an unsuitable table shape may still be copied, re-encoded or processed by Office. |
| JSON | Objects, arrays and scalars. Proteus rejects duplicate keys and integers outside the signed 64-bit range. Fractional values use double precision. |
| JSON Lines | `.jsonl` and `.ndjson` input, `.jsonl` output. One object per line, no blank records. A single JSON object becomes one line. Reading JSON Lines yields an array. |
| YAML | `.yaml` and `.yml` input. Single document, string keys, JSON-compatible scalars, lists and maps. No anchors, aliases, explicit tags or duplicate keys. |
| TOML | Object at the root. Supports nested tables and arrays. Typed date/time values, nulls and nonfinite numbers are unsupported. |
| XML | Repeated record structures such as `rows/row` convert directly to tabular data. Other simple trees retain the root, @attributes, #text and grouped repeated children. Proteus rejects DTDs, mixed content and unsupported namespaces. Plain string tables use `records/record` when field names permit. Other outputs use the supported [W3C XML representation of JSON](https://www.w3.org/TR/xpath-functions-31/#func-json-to-xml). |

Tables keep values as strings to preserve identifiers such as `00123`. CSV to TSV and TSV to CSV preserve column order. Exporting a flat object or a list of flat objects to a table takes the union of field names. Null, missing and empty values become blank cells. Check untrusted formula-like values before opening a table in spreadsheet software. Nested objects are never silently flattened. Comments, styling and key order may change when crossing formats.

The core reads UTF-8 and BOM-marked UTF-16. Select TXT, CSV or TSV as a matching target for encoding and line ending conversion. Choose UTF-8 with or without BOM, UTF-16 LE/BE with BOM, LF or CRLF. Explicit newline changes apply to the entire file, including text inside quoted cells. Automatic settings preserve bytes on a matching format. New data serializations default to UTF-8. Office-to-text and spreadsheet export keep the Office engine's own behavior.

Text input and output are capped at 32 MiB. Tables are limited to 100,000 rows, 4,096 columns and 500,000 data cells. JSON and XML depth is bounded at 64, and XML is limited to 250,000 elements. YAML and TOML have a separate 4 MiB UTF-8 limit, 32 levels and 100,000 nodes. Further expansion and target constraints are checked before publication. The data engine uses Qt Core and statically linked libyaml 0.2.7 and toml++ 3.4.0. See [the build settings](../cmake/DataFormats.cmake) and [notices](../third_party/data/SOURCES.txt).

## Office documents

Check [which office applications Proteus can use](EXPANSIONS.md#office-providers) under **Settings → Office conversion…**. The built-in integration requires Word for documents, Excel for spreadsheets or PowerPoint for presentations. A local LibreOffice installation can handle all three. Without a compatible program, you can still copy files in their original format, use [PDF tools](#pdf-tools) and work with [data and text](#data-and-text).

| Family | Accepted extensions | Targets |
| --- | --- | --- |
| Text | `.docx`, `.doc`, `.odt`, `.rtf`, `.txt` | PDF, DOCX, DOC, ODT, RTF, TXT |
| Spreadsheet | `.xlsx`, `.xls`, `.ods`, `.csv` | PDF, XLSX, XLS, ODS, CSV |
| Presentation | `.pptx`, `.ppt`, `.odp` | PDF, PPTX, PPT, ODP |
| PDF | `.pdf` | TXT, PDF copy, PNG, JPEG, split, page extraction and merge |

- Both engines work on a private copy. The Microsoft worker disables document macros for its dedicated instance. LibreOffice runs with a disposable profile and macros disabled. Page layout, fonts, formulas and complex objects can differ across formats. Check the output before relying on exact formatting.
- TXT and CSV accept UTF-8 or UTF-16 with a byte order mark. CSV uses commas and double quotes. Imported formula-like fields stay text. CSV export saves displayed values from the first sheet. Plain text omits images and formatting.
- The PDF worker checks page counts and extracts available text into UTF-8. Password-protected files and restricted text extraction are unsupported. A scan without a text layer reports that it requires OCR. There is no OCR or PDF layout reconstruction.
- Office files and PDFs are limited to 256 MiB. TXT, CSV and RTF have a 32 MiB limit. Package checks bound the file count, central directory and expanded data. Unsupported package structures, recognized active content, encryption and linked resources can lead to rejection. Macro-enabled extensions such as `.docm` and `.xlsm` are outside the allowlist.

## Studio formats

[Install or enable Studio](EXPANSIONS.md#install-a-package) to use the formats below. You can combine camera files and ordinary images in the same image batch. If Studio is missing, selecting a known Studio input opens a suggestion in the main window.

### Professional imaging

| New input | Scope |
| --- | --- |
| DNG, CR2, CR3, NEF, ARW, RAF, ORF, RW2, PEF, SRW | LibRaw 0.22.3, camera white balance, 16-bit sRGB development and orientation. The decoder unpacks the sensor data. It never substitutes an embedded JPEG. Actual support depends on the camera, compression and DNG variant. Ambiguous headerless `.raw` dumps are excluded. |
| PSD, PSB | Photoshop versions 1 and 2, 8 or 16 bits per channel, RGB or grayscale, at most one extra channel. Supports uncompressed, PackBits, ZIP and ZIP prediction composites. Files without a full composite need to be saved with maximum compatibility. No CMYK, Lab or layer reconstruction. XCF is excluded because its editable layer tree needs a separate renderer. |
| KRA, ORA | Static documents with a complete, matching full-canvas `mergedimage.png`. Checks the MIME type, canvas, selected archive entries and PNG structure. Preview images are excluded. |
| OpenEXR (`.exr`) | Single-part flat RGB or luminance images, optional alpha. Reads half or float channels, writes linear 32-bit floating point. |
| PFM (`.pfm`) | Linear float RGB or grayscale input, RGB output. |
| Radiance HDR (`.hdr`, `.rgbe`) | RGBE input and output. Negative values are clipped and transparency is lost. |
| JPEG 2000 (`.jp2`, `.j2k`, `.j2c`) | JP2 container or J2K codestream. Writes losslessly compressed 16-bit sRGB. |
| TIFF, BigTIFF (`.tif`, `.tiff`, `.btf`, `.tf8`) | Contiguous grayscale or RGB, optional alpha, strips or tiles. 8/16-bit unsigned or 32-bit float. Up to 1,024 pages. |
| TGA | Raw or RLE truecolor and grayscale. Exports 24/32-bit truecolor. |
| ICNS | Reads the largest PNG-backed icon and writes a set of transparent squares up to 1,024 pixels. |

The professional output choices include OpenEXR, Radiance HDR, PFM, JPEG 2000, J2K, 32-bit float TIFF, BigTIFF, TGA and ICNS. **Multipage TIFF** merges two or more checked images as 16-bit pages in display order (up to 67,108,864 total pixels). Select **TIFF pages to PNG** for one 16-bit PNG per page, or use the **TIFF page** control for conversion of a specific page. Selecting the original format still copies all pages. The file size limit of 512 MiB also applies to BigTIFF. It is a container choice for interoperability.

For explicit 16-bit PNG or TIFF output, preserve the embedded profile or convert to sRGB, linear sRGB, Display P3 or Adobe RGB. Untagged RGB uses sRGB by default. Floating-point images can contain values outside the display range. Converting to integer output can clip those values. Use EXR or float TIFF to preserve the extended range.

**Camera RAW → DNG** is an extra output choice when every checked file is an eligible camera RAW or an existing DNG. You can combine cameras and brands. Uncheck other images or incompatible RAW variants to make DNG available. DNG → DNG copies the original bytes to the destination, skips an identical file already there and numbers conflicting names. Proprietary camera formats and editable design formats remain input-only.

The worker writes a DNG 1.4 containing the original unpacked sensor samples before demosaicing. It uses lossless JPEG compression and falls back to uncompressed 16-bit samples if needed. The worker reopens each file, checks the color filter pattern, levels, orientation and calibration, and compares every sensor sample before publishing. Export requires a single supported Bayer or X-Trans frame and usable calibration data. Some models, multi-frame captures and reduced-size RAW variants cannot be exported to DNG. Existing development targets remain available for readable images.

Keep the original RAW. The DNG retains available exposure, lens and camera information, but omits proprietary metadata, embedded previews and the original file container. File size and appearance in different RAW editors can vary. A valid camera default crop is recorded as metadata. When that information is missing or inconsistent, the full active area is retained. Some readers may warn about limited interpolation padding at the edges.

In addition to the six normal targets, **PNG (16-bit)** and **TIFF (16-bit)** explicitly encode 16 bits per channel, including when the source already has a matching PNG or TIFF suffix. Original plain same-format targets still copy bytes. For a 16-bit RAW development or 16-bit design composite, even the ordinary PNG and TIFF targets retain the 16-bit samples.

The standard precision path checks sample layout, applies orientation once, keeps compatible ICC profiles and assigns an sRGB or corresponding gray profile to untagged images. It decodes new outputs and checks depth, dimensions, ICC data and every sample before publication. Exporting an 8-bit source to 16 bits cannot recover detail. The built-in HEIF, AVIF and JPEG XL readers still supply 8-bit channels.

The worker runs in a separate Windows job with a 4 GiB job memory limit, a 30-second inspection timeout and a 180-second conversion timeout. It uses the same per-image size limits as the core. The app checks the package paths and content during installation and verifies the worker and its private dependencies before launch. The worker uses the core application's Qt, image plugins and standard image codecs. It needs neither a system-wide RAW codec nor an installed photo editor.

### HDR imaging

Studio reads single-part OpenEXR, Radiance RGBE, Portable Float Map (.pfm) and supported 32-bit float TIFF/BigTIFF. Both byte orders and grayscale or RGB PFM input are supported. PFM export stores linear RGB without alpha. Float-to-float conversion can retain values outside the display range. Choose **HDR exposure** from −10 to +10 EV. A change of one EV scales linear light by two. Nonzero exposure reprocesses a matching HDR target. With ordinary image outputs, use automatic processing, highlight clipping, Reinhard or an approximate ACES filmic curve. Automatic preserves the previous rendering behavior. In a mixed image queue these settings apply only to checked floating-point sources. No HDR video mastering or exposure stacking is performed.

### Fonts

Import an individual TrueType (`.ttf`), OpenType (`.otf`), WOFF or WOFF2 font file. The font family is shown in the list. The underlying outlines determine which desktop format is offered when unpacking a web font. The tool repackages outlines and glyph tables without changing curve type or registering fonts in Windows. Collections and cross-outline conversion are unsupported. The worker enforces a 64 MiB input and 96 MiB expanded size limit. Repackaging drops invalidated DSIG signatures, web font metadata and private blocks. Matching-format copies retain the source bytes.

### Color and LUTs

- Import one-dimensional CUBE or SPI1D tables (2–65,536 samples), or three-dimensional CUBE, SPI3D and linearly shaped 3DL tables (2–129 grid points per axis). Only compatible destinations are shown for checked sources. 1D CUBE needs a common input range. A compound 1D shaper plus 3D table is unsupported.
- Export 3DL at 12 bits or export a compatible normalized 3D lookup table as a 16-bit Hald CLUT PNG. Hald is output only. A PNG dropped into the queue is treated as an image.
- To grade images, import the images, select PNG, TIFF, 16-bit PNG/TIFF, JPEG, BMP, WebP or ICO, then use **Choose LUT…**. This applies one local `.cube`, `.3dl`, `.spi1d` or `.spi3d` file to the entire checked batch, even for matching-format images. The worker prepares a 16-bit image with supported exposure, tone mapping and profile settings before grading. Clear the LUT field for an ungraded conversion. Video grading is outside this version.

### Media processing

With Studio installed, the host uses the core FFmpeg tools for ordinary audio probes, common lossy audio conversions and standard video conversions when supported. Encoder settings and track selection follow the Studio options. Text subtitle indices for standard containers come from the existing probe. Professional encoders, audio precision settings, animations and subtitle extraction still use Studio. The host verifies the worker and its private dependencies before each Studio launch. Output inspection and decode checks still run before publication.

### Pro Audio

- Inputs add AIFF/AIF/AIFC, ALAC in M4A or `.alac` and WavPack (`.wv`).
- Outputs add AIFF, ALAC and WavPack.
- WAV, AIFF and WavPack allow 16, 24 or 32 integer bits. ALAC and FLAC allow 16 or 24 bits. The sample rate menu offers common rates from 8 to 384 kHz. Automatic settings use the input rate and a suitable bit depth subject to the encoder's limits. Choosing a rate or bit depth explicitly requests re-encoding, including for a matching source format. Re-encoding can discard metadata, cover art and additional tracks.

### Pro Video

- Import AV1 (.ivf/.av1) and supported video tracks inside common containers.
- Studio adds 10-bit AV1 encoding in MP4 with Opus or as a silent IVF stream.
- **Animation** recognizes multi-frame GIF, APNG (.apng or .png) and animated WebP as video. Stills remain images. Export video to any of these three silent animation formats, or transcode an animation to a video format. Video conversion reads a single playback. Animation-to-animation conversions carry loop counts up to 65,535 plays, subject to frame timing and palette limitations. Animations created from video loop indefinitely. Detection reads a bounded header, so unusual GIFs with no loop marker and a first frame over 1 MiB can be rejected.
- **Subtitle** supports SRT, WebVTT (.vtt), ASS, SSA and LRC. Import subtitle files on their own, or choose **Extract** on video files. Extraction is available when every checked video has a supported text track. The track number is one-based among readable text tracks in each file. Bitmap OCR, burning subtitles into video and embedding new tracks are outside this version.
- Use UTF-8 or BOM-marked UTF-16 text up to 16 MiB and 100,000 cues. Conversion writes UTF-8 plain captions and timing. Styling, position, script effects and comments may be lost. ASS/SSA use centisecond resolution. LRC stores starts only. Its end times are inferred from the next start or a three-second fallback. Matching-format copies retain the original bytes.

### Vector graphics

Import static SVG and supported EPS, EMF and WMF drawings. Convert to SVG or PDF for vector output. JPEG, PNG, TIFF, BMP, WebP and ICO use the raster export path. Choose 36–600 DPI, with 96 DPI as the base size. ICO uses the icon encoder's fixed sizes. A matching target copies the original file.

The worker supports a restricted drawing subset. EPS uses a basic path parser and never runs a PostScript interpreter. Static SVG must be self-contained. Active content, linked resources, unsupported effects and unsupported metafile commands can be rejected. Text may depend on installed fonts. Inspect a representative drawing before converting a large batch.

## Helper processes and time limits

The application starts bundled helpers by absolute path with separate argument lists. It uses Windows job objects for process-tree cleanup and memory limits. Canceling or closing the application stops the running helper. A PDF page operation has a 300-second limit and repacking or extraction has a 600-second limit. A media probe or PDF inspection has a 20-second limit, a PDF text extraction 120 seconds, a Microsoft Office attempt 60 seconds, each LibreOffice attempt 180 seconds, and an audio or video transcode 12 hours. Job limits help contain failures. Use trusted local files.
