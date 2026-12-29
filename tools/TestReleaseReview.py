# SPDX-License-Identifier: GPL-3.0-only
# Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
"""Offline regression checks for the release gates. No build cache needed."""
import tempfile
import unittest
from pathlib import Path

import CheckRuntimeSources as sources
from ReviewRelease import check_flags, check_iconv_map, check_office_files


class ReleaseChecks(unittest.TestCase):
    options = ["--disable-static", "--enable-shared", "--enable-gpl", "--enable-version3",
               "--disable-encoders", "--disable-decoders", "--disable-mediafoundation"]

    def test_builtin_office(self):
        names = ["tools/office/engineer_office.exe", "Proteus.exe"]
        check_office_files(names)
        check_office_files(["extensions/studio/ffmpeg.exe"], core=False)
        with self.assertRaises(ValueError):
            check_office_files(names, core=False)
        for bad in (names[1:], names + ["program/soffice.com"], names + ["extensions/office/engineer-office.json"],
                    names + ["tools/office/OfficeFilters.json"], names + names):
            with self.assertRaises(ValueError):
                check_office_files(bad)

    def test_iconv(self):
        good = b"../deps/lib/libiconv.a(iconv.o)\n"
        check_iconv_map(good)
        check_iconv_map(good.replace(b"/", b"\\"))
        other = b"vendor/lib/libiconv.a(localcharset.o)"
        for data in (b"", other, good + other):
            with self.assertRaises(ValueError):
                check_iconv_map(data)

    def test_configuration(self):
        def check(actual, reported, studio=False):
            check_flags((" ".join(actual) + "\0").encode(), reported, studio, "test")
        check(self.options, self.options)
        studio = self.options + ["--enable-libaom"]
        check(studio, studio, True)
        for flags in (self.options[:-1], self.options + ["--enable-nonfree"], self.options + ["--enable-libx264"],
                      self.options + ["--enable-mediafoundation"], self.options + ["--enable-decoder=h264"],
                      self.options + ["--enable-encoder=aac"], self.options + ["--enable-parser=hevc"], studio):
            with self.assertRaises(ValueError):
                check(flags, flags)
        with self.assertRaises(ValueError):
            check(self.options, self.options + ["--disable-network"])

    def test_bad_archive(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder)
            (path / "libiconv-1.17.tar.gz").write_bytes(b"wrong")
            with self.assertRaisesRegex(ValueError, "Source mismatch"):
                sources.read_archive(path, "libiconv-")


if __name__ == "__main__":
    unittest.main()
