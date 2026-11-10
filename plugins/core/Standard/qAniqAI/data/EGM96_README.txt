egm96_15.bin - the EGM96 geoid, for 3D Tiles (src/ccTilesIO.cpp, Tiles3D::GeoidHeight)

What: the height of the EGM96 geoid ("sea level") above the WGS 84 ellipsoid, every 15 minutes of latitude and
longitude over the whole Earth. A height above sea level + this = the height above the ellipsoid that 3D Tiles (ECEF)
takes. Used only for a scan whose heights are above sea level (its coordinate system says so, or the user asks); GNSS
heights are above the ellipsoid already.

Source: PROJ's grid us_nga_egm96_15.tif (cdn.proj.org, PROJ-data us_nga), "Derived from work by NGA. Public Domain" -
the US National Geospatial-Intelligence Agency's EGM96 15' grid (egm96_15.gtx), the grid PROJ and GDAL use for
EPSG:5773 (EGM96 height). Downloaded 10 Nov 2026.

Layout (little-endian): "LCMEGM96" (8 bytes), int32 rows (721), int32 columns (1440), double first latitude (90),
double first longitude (-180), double step (0.25 degree); then Qt's qCompress layout (a big-endian uint32 of the size,
then a zlib stream) of rows x columns int16: centimetres, each row as differences from the value before it (the first
from 0). Row r is latitude 90 - 0.25 r, column c longitude -180 + 0.25 c (grid points, as the GeoTIFF's PixelIsPoint).
Read back: the same as PROJ's grid to 5 mm (the centimetre rounding); between grid points bilinear, as PROJ.
Made by docs/dev/tools/geoid_pack.py.
