# SPDX-License-Identifier: GPL-3.0-only
# Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
"""Apply the vendor patch set to disposable source files. No downloads or compilation."""
import csv
import hashlib
import re
import shutil
import subprocess
import tarfile
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RECORDS = ROOT / "third_party/redistribution"


def table(path):
    return list(csv.DictReader(path.read_text("utf-8-sig").splitlines(), delimiter="\t"))


def read_archive(cache, prefix):
    candidates = [r for r in table(ROOT / "docs/UPSTREAM.tsv") if r["filename"].startswith(prefix)]
    if len(candidates) != 1:
        raise ValueError(f"Ambiguous source prefix {prefix}")
    row = candidates[0]
    path = cache / row["filename"]
    with path.open("rb") as source:
        if hashlib.file_digest(source, "sha256").hexdigest() != row["sha256"]:
            raise ValueError(f"Source mismatch for {path.name}")
    return path


def read_patches(cache):
    with tarfile.open(read_archive(cache, "mingw-builds-")) as src:
        for row in table(RECORDS / "MediaPatches.tsv"):
            path = row["patch"]
            item, = [x for x in src if x.isfile() and x.name.endswith("/" + path)]
            patch = src.extractfile(item).read()
            if hashlib.sha256(patch).hexdigest() != row["sha256"]:
                raise ValueError(f"Unexpected vendor patch {path}")
            yield row, patch


def check(cache):
    tool = shutil.which("patch")
    if not tool:
        git = shutil.which("git")
        tool = Path(git).parents[1] / "usr/bin/patch.exe" if git else None
        if not tool or not tool.is_file():
            raise FileNotFoundError("Install Git for Windows with patch.exe or put GNU patch on PATH")
    patches = list(read_patches(cache))
    stamp = (RECORDS / "MediaBuild.txt").read_text("utf-8")
    listed = [p for line in stamp.splitlines() if line.startswith("patches ")
              for p in line.split(":", 1)[1].strip().split(", ") if p]
    if len(listed) != 17 or listed != [r["patch"] for r, _ in patches]:
        raise ValueError("Review the upstream runtime patch inventory and its order")
    for component, prefix in [("libiconv", "libiconv-"), ("mingw-w64", "mingw-crt-"), ("gcc", "gcc-")]:
        selected = [(r, p) for r, p in patches if r["component"] == component]
        inputs = set()
        for row, data in selected:
            for name in re.findall(rb"^(?:---|\+\+\+)\s+([^\s]+)", data, re.M):
                if name == b"/dev/null":
                    continue
                parts = name.decode().split("/")[int(row["strip"]):]
                if not parts or any(not re.fullmatch(r"[\w+.-]+", s) or s in (".", "..") for s in parts):
                    raise ValueError(f"Invalid patch path {name}")
                inputs.add("/".join(parts))
        with tempfile.TemporaryDirectory(prefix="media-src-") as tmp:
            # Only copy regular files touched by diffs, ignoring archive metadata and links.
            with tarfile.open(read_archive(cache, prefix), "r|*") as src:
                for entry in src:
                    name = entry.name.partition("/")[2]
                    if entry.isfile() and name in inputs:
                        dest = Path(tmp) / name
                        dest.parent.mkdir(parents=True, exist_ok=True)
                        dest.write_bytes(src.extractfile(entry).read())
            for row, data in selected:
                result = subprocess.run([tool, "--batch", "--forward", "--no-backup-if-mismatch",
                                         "-p" + row["strip"]], cwd=tmp, input=data, capture_output=True)
                log = (result.stdout + result.stderr).decode("utf-8", "replace")
                if result.returncode:
                    raise ValueError(f"Cannot apply {row['patch']}\n{log[-800:]}")
                details = " | ".join(s.strip() for s in log.splitlines() if s.startswith("Hunk #"))
                yield (row["component"], row["patch"], row["sha256"], "applied",
                       log.lower().count("with fuzz"), details)


if __name__ == "__main__":
    import sys
    for record in check(Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build/tool-cache/distribution"):
        print(*record, sep="\t")
