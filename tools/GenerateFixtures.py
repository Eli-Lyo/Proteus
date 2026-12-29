# SPDX-License-Identifier: GPL-3.0-only
"""Regenerate the synthetic camera and one-slide Office regression files."""
import argparse
import io
from pathlib import Path
from struct import pack
from zipfile import ZipFile, ZipInfo


def bayer_dng():
    # A little-endian single-strip RGGB ramp. EXIF orientation 6 swaps the axes.
    w, h, start = 128, 80, 1024
    entries = {}
    for tag, value in {254: 0, 256: w, 257: h, 273: start, 278: h,
                       279: w*h*2, 50717: 65535}.items():
        entries[tag] = (4, 1, pack("<I", value))
    for tag, value in {258: 16, 259: 1, 262: 32803, 274: 6, 277: 1, 284: 1,
                       50711: 1, 50714: 0, 50778: 21}.items():
        entries[tag] = (3, 1, pack("<H", value))
    for tag, name in {271: "Proteus", 272: "Test DNG", 50708: "Proteus Test DNG"}.items():
        entries[tag] = (2, len(name)+1, name.encode("ascii") + b"\0")
    entries[33421] = (3, 2, pack("<HH", 2, 2))
    for tag, values in {33422: [0, 1, 1, 2], 50706: [1, 4, 0, 0],
                        50707: [1, 2, 0, 0], 50710: [0, 1, 2]}.items():
        entries[tag] = (1, len(values), bytes(values))
    entries[50721] = (10, 9, b"".join(pack("<ii", int(i % 4 == 0), 1) for i in range(9)))
    entries[50728] = (5, 3, pack("<II", 1, 1)*3)
    ifd = bytearray(b"II" + pack("<HIH", 42, 8, len(entries)))
    extra = bytearray()
    for tag, (kind, count, data) in sorted(entries.items()):
        if len(data) > 4:
            offset = 14 + 12*len(entries) + len(extra)
            extra.extend(data + b"\0" * (len(data) % 2))
            data = pack("<I", offset)
        ifd.extend(pack("<HHI4s", tag, kind, count, data))
    ifd.extend(bytes(4) + extra)
    assert len(ifd) <= start
    return ifd.ljust(start, b"\0") + b"".join(
        pack("<H", 1024 + 320*x + 240*y) for y in range(h) for x in range(w))


def presentation(custom):
    mime = "application/vnd.oasis.opendocument.presentation"
    ns = "urn:oasis:names:tc:opendocument:xmlns:"
    namespaces = {"office": "office", "draw": "drawing", "text": "text", "style": "style",
                  "svg": "svg-compatible", "fo": "xsl-fo-compatible", "presentation": "presentation"}
    attrs = " ".join(f'xmlns:{k}="{ns}{v}:1.0"' for k, v in namespaces.items())
    pos = 'draw:style-name="Box" svg:x="1cm" svg:y="2cm" svg:width="16cm" svg:height="3cm"'
    label = "<text:p>Slide content</text:p>"
    if custom:
        shape = (f'<draw:custom-shape {pos}>{label}'
                 '<draw:enhanced-geometry draw:type="ooxml-rect" svg:viewBox="0 0 16000 3000" '
                 'draw:text-areas="0 0 16000 3000" draw:enhanced-path="M 0 0 L 16000 0 16000 3000 0 3000 Z N"/>'
                 '</draw:custom-shape>')
    else:
        shape = f'<draw:frame {pos}><draw:text-box>{label}</draw:text-box></draw:frame>'
    styles = f"""<office:document-styles {attrs} office:version="1.2">
<office:styles><style:style style:name="Box" style:family="graphic">
<style:graphic-properties draw:stroke="none" draw:fill="none"/>
<style:text-properties fo:font-size="20pt" fo:color="#102635"/>
</style:style></office:styles>
<office:automatic-styles><style:page-layout style:name="Screen">
<style:page-layout-properties fo:page-width="28cm" fo:page-height="15.75cm" style:print-orientation="landscape"/>
</style:page-layout></office:automatic-styles>
<office:master-styles><style:master-page style:name="Default" style:page-layout-name="Screen"/></office:master-styles>
</office:document-styles>"""
    content = f"""<office:document-content {attrs} office:version="1.2">
<office:body><office:presentation><draw:page draw:name="Test" draw:master-page-name="Default">
{shape}
</draw:page></office:presentation></office:body></office:document-content>"""
    manifest = f"""<manifest:manifest xmlns:manifest="{ns}manifest:1.0" manifest:version="1.2">
<manifest:file-entry manifest:full-path="/" manifest:media-type="{mime}"/>
<manifest:file-entry manifest:full-path="content.xml" manifest:media-type="text/xml"/>
<manifest:file-entry manifest:full-path="styles.xml" manifest:media-type="text/xml"/>
</manifest:manifest>"""
    buf = io.BytesIO()
    with ZipFile(buf, "w") as z:
        for name, text in [("mimetype", mime), ("META-INF/manifest.xml", manifest),
                           ("content.xml", content), ("styles.xml", styles)]:
            item = ZipInfo(name)
            item.create_system = 0
            item.external_attr = 0x20
            z.writestr(item, text.encode("utf-8"))
    return buf.getvalue()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true", help="Replace the three generated fixtures")
    options = parser.parse_args()
    fixtures = Path(__file__).resolve().parents[1] / "tests" / "fixtures"
    for filename, expected in [("pro-bayer-orientation6.dng", bayer_dng()),
                               ("slide-rect.odp", presentation(False)), ("slide.odp", presentation(True))]:
        path = fixtures / filename
        if options.write:
            path.write_bytes(expected)
        if path.read_bytes() != expected:
            raise SystemExit(f"{filename} differs from the generator")
        print(f"{filename} OK")
