Studio Color & LUT
This worker uses the existing Qt image codecs and the Studio imaging worker.
No external color toolkit is required.

Accepts single-stage 1D and 3D Cube text, SPI1D (1 or 3 channels),
SPI3D and uniformly spaced integer 3DL. Three-dimensional grids support
2 to 129 nodes per axis. One-dimensional tables support 2 to 65536 entries.
3DL export uses 12-bit samples. SPI3D requires a unit domain. 3DL and
Hald PNG require unit domains and normalized samples. Hald PNG uses
16-bit RGB and a square grid size, interpolating the source where needed.
The Hald image is an export and is treated as a normal PNG on import.
When applying a table to a picture, the selected working color profile and
tone mapping are applied first. LUT interpolation operates directly on the
resulting RGB values. Input coordinates outside the table clamp to the edge.
Values outside the display range clamp on output to an integer picture.

Format references
https://github.com/AcademySoftwareFoundation/OpenColorIO/tree/main/src/OpenColorIO/fileformats
https://ffmpeg.org/ffmpeg-filters.html#lut3d
