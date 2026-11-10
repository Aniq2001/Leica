# Makes data/egm96_15.bin (the EGM96 geoid for 3D Tiles, see data/EGM96_README.txt) from PROJ's us_nga_egm96_15.tif
# (cdn.proj.org; public domain, NGA). Needs numpy and Pillow.
#   python geoid_pack.py us_nga_egm96_15.tif ..\..\..\data\egm96_15.bin
import struct
import sys
import zlib

import numpy as np
from PIL import Image

grid = np.array(Image.open(sys.argv[1]), dtype=np.float64)  # 721 rows (latitude 90 .. -90), 1440 columns (-180 .. 179.75)
assert grid.shape == (721, 1440), grid.shape
cm = np.round(grid * 100).astype(np.int32)
deltas = np.diff(cm, axis=1, prepend=0)
assert np.abs(deltas).max() < 32767
raw = deltas.astype('<i2').tobytes()
body = struct.pack('>I', len(raw)) + zlib.compress(raw, 9)  # (Qt's qCompress layout: big-endian size, then zlib)
head = b'LCMEGM96' + struct.pack('<iiddd', 721, 1440, 90.0, -180.0, 0.25)
with open(sys.argv[2], 'wb') as f:
    f.write(head + body)
back = np.frombuffer(zlib.decompress(body[4:]), dtype='<i2').reshape(721, 1440).astype(np.int32).cumsum(axis=1) / 100.0
print('%d bytes, largest difference from the grid %.3f m' % (len(head + body), np.abs(back - grid).max()))
