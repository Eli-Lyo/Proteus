# Import and conversion performance

[Proteus](../README.md) · [Formats and limits](FORMATS.md) · [Build and test](BUILD.md)

## What the progress bar measures

Each checked file contributes an equal share to the bar. A large video can take longer than the rest of the queue combined. Use the elapsed time and processed file count alongside the percentage.

| Operation | Progress signal |
| --- | --- |
| Standard image conversion | Decode, encode, verify and save in three stages |
| Audio or video with a known duration | Encoded timestamps |
| Same-format copy | Bytes copied and compared |
| Streaming table conversion | Bytes read in each pass, including verification |
| Other operations | File completion when intermediate measurements are unavailable |

The activity indicator runs until a measurement is available. A successful batch stays at 100% until the list or settings change. Cancellation keeps files that were already saved.

## Import

Drop and picker imports classify local files on a worker thread before asking about mixed categories. Each batch checks Studio animation support once and reuses the detected GIF, PNG and WebP classifications. The dialog and queue changes stay on the GUI thread. Canceling classification keeps the current queue. Content inspection, file identity checks and pre-launch tool verification still run. Font and LUT targets check tool availability per distinct format, then intersect the options allowed by each checked row.

## Image scheduling

The [image scheduler](../src/app/ImageSchedule.h) can run independent conversions to JPEG, PNG, WebP, BMP, TIFF or ICO in parallel. It uses half the available logical CPU count, rounded down and clamped to two through eight workers. The number of eligible images also limits concurrency. For example, with eight available logical CPUs, a batch of ten eligible images can use up to four workers.

On Windows, the process affinity mask limits the available CPU count. A single CPU, a single image, merged outputs, LUT processing and other categories use the serial path. Studio image inputs and images with unknown dimensions run alone. The scheduler reserves output names in queue order.

The scheduler estimates memory from stored and displayed dimensions, input bytes and codec type. It budgets a quarter of available physical and commit memory, capped at 1 GiB, for concurrent work. A single large image may run on its own even if its estimated cost exceeds that budget. A codec's actual allocations can differ from the estimate.

## PNG compression

For large truecolor images, the encoder samples local detail on a 32 × 32 grid. Textured images use faster lossless compression. Other images keep Qt's default setting. This can affect output size. Cancellation can interrupt the write between PNG chunks.

## Streaming tables

At 64 KiB and above, CSV, TSV, JSON arrays and JSON Lines use a streaming reader for inspection and conversion between these formats. It retains the current record, column information and buffered blocks. JSON records going to CSV or TSV require a first pass for late columns, followed by a second pass that checks the input digest. Staged files are re-read, parsed and compared to the bytes written using SHA-256. Table-to-JSON conversions also verify decoded cells. Short reads and unexpected growth fail validation. The [32 MiB and table limits](FORMATS.md#data-and-text) still apply.

Smaller inputs, JSON roots other than arrays, hierarchical conversions involving XML, YAML or TOML and explicit same-format text rewrites use the document path. Matching formats with automatic settings still preserve the source bytes.

## Compare builds

Start with the [build and test instructions](BUILD.md). Use `data.convert`, `image.convert`, `ui.import` and `ui.categories` to catch changes in conversion and import behavior. Set `ENGINEER_STUDIO_TEST_ZIP` to the absolute path of a compatible Studio package to include its conditional tests.

For timing comparisons, use the same Release configuration, machine, inputs and output format. Start with an empty output directory for each run. Record the CPU count available to the process, peak memory, storage type and whether files have already been read. Measure import separately from conversion.

| Workload | What to measure |
| --- | --- |
| Many small PNGs | Time to populate the queue and respond to cancellation while sorting |
| Mixed photos and flat artwork | Elapsed conversion time, peak memory, output size and decoded pixels |
| JSON Lines with new fields near the end | CSV row count, late columns and memory use over both passes |

Treat first-run and repeated measurements separately. Timing a small, cached image import tells you little about decoding full-resolution photos.
