# SPDX-License-Identifier: GPL-3.0-only
# Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
"""Offline release inventory. Read archives as data, never run their contents."""
import argparse
import csv
import hashlib
import json
import re
import shlex
import subprocess
import zipfile
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def file_hash(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def table(path):
    return list(csv.DictReader(path.read_text("utf-8-sig").splitlines(), delimiter="\t"))


def write_table(path, rows):
    with path.open("x", encoding="utf-8", newline="") as stream:
        csv.writer(stream, delimiter="\t", lineterminator="\n").writerows(rows)


OFFICE_WORKER = "tools/office/engineer_office.exe"


def check_office_files(paths, core=True):
    related = [n for n in paths if n.lower().startswith(("tools/office/", "tools/microsoft/", "extensions/office/"))
               or Path(n).name.lower() in {"soffice.bin", "soffice.exe", "soffice.com", "mergedlo.dll",
                                             "engineer_office.exe", "engineer-office.json", "officefilters.json"}]
    require(related == ([OFFICE_WORKER] if core else []), "Unexpected Office files in core or Studio")


def check_flags(data, options, studio, label):
    start = data.find(b"--disable-static")
    require(start >= 0, f"Missing FFmpeg configuration for {label}")
    embedded = data[start:].split(b"\0", 1)[0].decode("ascii")
    require(shlex.split(embedded) == options, f"Configuration mismatch for {label}")
    require({"--enable-gpl", "--enable-version3", "--enable-shared"} <= set(options)
            and b"--enable-nonfree" not in data and ("--enable-libaom" in options) == studio
            and {"--disable-encoders", "--disable-decoders", "--disable-mediafoundation"} <= set(options)
            and not any(opt.startswith(("--enable-libx264", "--enable-libx265", "--enable-libopenh264",
                                        "--enable-mediafoundation")) for opt in options)
            and not any(re.search(r"264|265|hevc|aac", opt) for opt in options
                        if opt.startswith(("--enable-encoder=", "--enable-decoder=", "--enable-parser=",
                                           "--enable-bsf="))),
            f"Unexpected flags in {label}")


def check_iconv_map(data):
    paths = re.findall(rb"(\S*libiconv\.a)\((?:iconv|localcharset)\.o\)", data.replace(b"\\", b"/"))
    require(paths and all(p.endswith(b"/deps/lib/libiconv.a") for p in paths),
            "Link map does not confirm the source-built libiconv")


def check_source_pairs(cache):
    receipts = table(ROOT / "third_party/redistribution/MSYS2-Receipts.tsv")
    sources = {r["filename"]: r["sha256"] for r in table(ROOT / "docs/UPSTREAM.tsv")}
    recipes = {"core": "cmake/BuildFFmpeg.cmake", "studio": "tools/pro_video/Build.cmake"}
    require(len({r["source_package"] for r in receipts}) == 10, "Media source count")
    for row in receipts:
        name = row["binary_package"]
        require(sources[row["source_package"]] == row["source_sha256"], name)
        require(row["pkgbuild_sha256"] == row["buildinfo_pkgbuild_sha256"], name)
        package = name.removeprefix("mingw-w64-x86_64-").removesuffix("-any.pkg.tar.zst")
        for build in row["recipe"].split(","):
            recipe = (ROOT / recipes[build]).read_text("utf-8")
            pattern = r'mingw_package\("' + re.escape(package) + r'"\s+"' + row["binary_sha256"] + r'"\)'
            require(re.search(pattern, recipe), f"Recipe mismatch for {build}/{name}")
        folder = "pro-video" if row["recipe"] == "studio" else "ffmpeg"
        require(file_hash(cache / folder / name) == row["binary_sha256"], name)


def check_payload(z, prefix, pin):
    names = z.namelist()
    require(len(names) == len(set(names)) and all(n.startswith(prefix) for n in names), prefix)
    code = (ROOT / pin).read_text("utf-8")
    marker = f"engineer-{prefix.split('/')[1]}.json"
    paths = sorted(n.removeprefix(prefix) for n in names if n != prefix + marker)
    records = {n: digest(z.read(prefix + n)) for n in paths}
    receipt = digest("".join(f"{h}  {n}\n" for n, h in records.items()).encode())
    require(receipt in code and prefix + marker in names, f"Unknown payload in {prefix}")
    return records


def media(build, scope, z):
    studio = scope == "studio"
    base = build / ("studio/media" if studio else "engines")
    sdk = base / ("sdk" if studio else "sdk/ffmpeg-9.1-shared")
    pins = ROOT / "third_party/redistribution/MediaRuntime.tsv"
    require((base / "runtime-verified.tsv").read_bytes() == pins.read_bytes(), "Wrong toolchain record")
    options = (base / "configure-options.txt").read_text("utf-8").splitlines()
    require(options[0] == "--disable-static" and all(
        re.fullmatch(r"--[\w=,+./* -]+", option) for option in options), "Inspect exported FFmpeg flags")
    prefix = "extensions/studio/" if studio else "tools/ffmpeg/"
    targets = ["avcodec-63.dll", "avfilter-12.dll", "avformat-63.dll", "avutil-61.dll",
               "swresample-7.dll", "swscale-10.dll", "ffmpeg.exe", "ffprobe.exe"]
    if not studio:
        targets.append("avdevice-63.dll")
    require(not any(re.search(r"(?:lib)?(?:x26[45]|de265|openh264).*\.dll$", n, re.I)
                    for n in z.namelist()), "Unexpected codec library")
    for target in targets:
        data = z.read(prefix + target)
        require(data == (sdk / target).read_bytes(), f"SDK mismatch for {scope}/{target}")
        check_flags(data, options, studio, f"{scope}/{target}")
        link_map = base / "link-maps" / (target.replace(".exe", "_g.exe") + ".map")
        map_data = link_map.read_bytes()
        members = defaultdict(set)
        for archive, obj in re.findall(rb"([\w+.-]+\.a)\(([^()\r\n]+)\)", map_data):
            members[archive.decode("ascii")].add(obj)
        require("libgcc.a" in members, f"Missing link evidence for {scope}/{target}")
        if target == "ffmpeg.exe":
            for mode in ("-decoders", "-encoders"):
                lines = subprocess.check_output(
                    [sdk / target, "-hide_banner", mode], timeout=15, text=True)
                names = set(re.findall(r"^ [VAS]\S{5}\s+(\S+)", lines, re.M))
                expected = ({"vp9", "opus", "alac", "libdav1d"} if mode == "-decoders"
                            else {"libvpx-vp9", "libopus", "alac", "mjpeg"})
                require(expected <= names, f"Missing {scope} {mode}: {expected - names}")
                forbidden = {n for n in names if re.search(
                    r"264|265|h26[13]|aac|hevc|avc1|_mf$|ac3|dca|dts|prores|dnxhd|mpeg[124]|wm[av]|^ape$", n)}
                require(not forbidden,
                        f"Unexpected {scope} {mode}: {forbidden}")
        if target == "avcodec-63.dll":
            check_iconv_map(map_data)
            expected = {"libmp3lame.a", "libmpg123.a", "libiconv.a",
                        "libdav1d.a", "libogg.a", "libopus.a", "libvorbis.a", "libvpx.a", "libz.a"}
            if studio:
                expected.update({"libaom.a", "libwebp.a"})
            require(expected <= members.keys(), f"Missing {expected - members.keys()}")
        sha = digest(data)
        for archive, objects in sorted(members.items()):
            yield scope, target, sha, archive, len(objects)


def check_notices(core, studio):
    for name in ["LICENSE", "AUTHORS.md", "THIRD_PARTY_NOTICES.md", "docs/LICENSING.zh-CN.md",
                 "SOURCE-ACCESS.txt", "docs/RC7-REVIEW.zh-CN.md",
                 "third_party/redistribution/MediaRuntime.tsv", "third_party/redistribution/MediaBuild.txt",
                 "third_party/redistribution/MediaPatches.tsv",
                 "docs/UPSTREAM.tsv", "third_party/redistribution/MSYS2-Receipts.tsv",
                 "third_party/ffmpeg/libvpx-PATENTS.txt", "third_party/ffmpeg/dav1d-PATENTS.txt",
                 "third_party/redistribution/Qt-Attributions.txt"]:
        require(core.read(name) == (ROOT / name).read_bytes(), f"Wrong release notice {name}")
    for name in ["notices/qt/GPLv3.txt", "notices/qt/LGPLv3.txt",
                 "notices/libheif-1.23.7-COPYING.txt", "notices/RuntimeNotices.txt", "tools/pdf/LICENSE",
                 "notices/libaom-3.15.3-PATENTS.txt", "notices/libjxl-0.13.0-PATENTS.txt",
                 "tools/archive/notices/libarchive-COPYING.txt"]:
        require(core.read(name).strip(), name)
    for module in ("qtbase", "qtimageformats", "qtsvg", "qttranslations"):
        require(json.loads(core.read(f"notices/qt/{module}-6.12.1.cdx.json"))["bomFormat"] == "CycloneDX", module)
    for z, prefix in [(core, "tools/ffmpeg/notices/"), (studio, "extensions/studio/notices/")]:
        for name in ("FFmpeg-COPYING.GPLv3", "FFmpeg-COPYING.LGPLv2.1", "lame-COPYING",
                     "lame-LICENSE", "mpg123-COPYING", "libiconv-COPYING.LIB", "libiconv-COPYING", "GCC-COPYING.RUNTIME",
                     "MinGW-w64-COPYING", "winpthreads-COPYING", "libvpx-PATENTS", "dav1d-PATENTS"):
            name += ".txt"
            require(z.read(prefix + name) == (ROOT / "third_party/ffmpeg" / name).read_bytes(), name)
    check_payload(studio, "extensions/studio/", "cmake/StudioRelease.h")


def review(build, dest, cache, version, upstream):
    require(upstream, "Release review requires matching upstream archives")
    check_source_pairs(cache)
    core = dest / f"Proteus-v{version}-win-x64.zip"
    studio = dest / "Proteus-Studio-1.2.0.prex"
    require(list(dest.glob("*.prex")) == [studio], "Only the Studio expansion may ship")
    components = []
    for row in table(ROOT / "docs/COMPONENTS.tsv"):
        field = "name" if row["terms"].startswith("See ") else "id"
        components.append({"type": "library", "name": row["name"], "version": row["version"],
                           "licenses": [{"license": {field: row["terms"]}}],
                           "properties": [{"name": "proteus:package", "value": row["scope"]}]})
    links = [("package", "target", "target_sha256", "archive", "distinct_members")]
    with zipfile.ZipFile(core) as c, zipfile.ZipFile(studio) as s:
        check_notices(c, s)
        check_office_files(c.namelist())
        check_office_files(s.namelist(), core=False)
        worker_hash = digest(c.read(OFFICE_WORKER))
        require(worker_hash == file_hash(build / "Release" / OFFICE_WORKER), "Office helper mismatch")
        pin = (build / "generated/Release/OfficeWorkerDigest.h").read_text("ascii")
        require(f'officeWorkerSha256 = "{worker_hash}"' in pin, "Wrong Office helper digest")
        records = table(dest / "runtime-files.tsv")
        expected = {n for n in c.namelist() if re.match(r"^(?:Qt6|[^/]+/q|msvcp|vcruntime).+\.dll$", n)}
        require(len(records) == 21 and {r["file"] for r in records} == expected, "Runtime inventory mismatch")
        for r in records:
            require(digest(c.read(r["file"])) == r["sha256"], r["file"])
        access = c.read("SOURCE-ACCESS.txt").decode("utf-8")
        for suffix in ("source.zip", "cached-sources.zip"):
            name = f"Proteus-v{version}-{suffix}"
            require(name in access and (dest / name).is_file(), f"Source reference missing for {name}")
        for scope, z in [("core", c), ("studio", s)]:
            links.extend(media(build, scope, z))
            media_root = build / ("engines" if scope == "core" else "studio/media")
            stamp = (media_root / "libiconv.sha256").read_text("ascii").strip()
            require(re.fullmatch(r"[a-f0-9]{64}  libiconv\.a", stamp), "Invalid iconv build receipt")
            (dest / f"ffmpeg-{scope}-iconv.txt").write_text(stamp + "\n", encoding="ascii")
            (dest / f"ffmpeg-{scope}-options.txt").write_bytes((media_root / "configure-options.txt").read_bytes())
            for name in sorted(z.namelist()):
                if name.lower().endswith((".exe", ".dll", ".com")):
                    components.append({"type": "file", "name": scope + "/" + name,
                                       "hashes": [{"alg": "SHA-256", "content": digest(z.read(name))}]})
    for archive in (core, studio):
        components.append({"type": "file", "name": archive.name,
                           "hashes": [{"alg": "SHA-256", "content": file_hash(archive)}]})
    bom = {"bomFormat": "CycloneDX", "specVersion": "1.6", "version": 1,
           "metadata": {"component": {"type": "application", "name": "Proteus", "version": version,
                                      "licenses": [{"license": {"id": "GPL-3.0-only"}}]}},
           "components": components}
    write_table(dest / "media-links.tsv", links)
    (dest / "Proteus.cdx.json").write_text(json.dumps(bom, indent=2) + "\n", encoding="utf-8")
    if upstream:
        from CheckRuntimeSources import check
        patches = list(check(cache / "distribution"))
        write_table(dest / "runtime-patches.tsv",
                    [("component", "patch", "sha256", "status", "fuzzy_hunks", "hunk_details"), *patches])
        with zipfile.ZipFile(dest / f"Proteus-v{version}-cached-sources.zip") as z:
            for row in table(ROOT / "docs/UPSTREAM.tsv"):
                name = "tool-cache/distribution/" + row["filename"]
                with z.open(name) as stream:
                    require(hashlib.file_digest(stream, "sha256").hexdigest() == row["sha256"], name)
    print(f"Verified notices, 10 media package pairs and {len(links)-1} link-map rows. Verified the built-in Office helper.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("build", "dest", "cache"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--version", required=True)
    parser.add_argument("--upstream", action="store_true")
    review(**vars(parser.parse_args()))
