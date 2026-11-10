# An independent check of a 3D Tiles tileset written by Leica Cloud Mapper (src/ccTilesIO.cpp) - the rules of the 3D Tiles
# 1.0 specification (github.com/CesiumGS/3d-tiles) and the 3D Tiles Archive Format 1.3, checked byte by byte, and where the
# tiles end up on the globe. For when Cesium's own 3d-tiles-validator (npm) cannot be run.
#
#   python check_3dtiles.py <tileset.json | file.3tz> [--utm ZONE[N|S] MINE MAXE MINN MAXN] [--picture top.png]
#
# --utm: the scan's box in UTM metres (a LAS header's), turned to longitude / latitude here (Kruger's series, not GDAL)
# and compared with where the tiles are. --picture: a top view of every tile without children (points in their colours,
# models' corners in their texture's colours), longitude / latitude, the --utm box drawn on it.
# Needs numpy; Pillow for the textures and the picture.
import io
import json
import math
import struct
import sys
import zipfile
import hashlib

import numpy as np

problems = []
notes = []


def problem(text):
    problems.append(text)


# ---------------------------------------------------------------------------------------------------------------------
# WGS 84
# ---------------------------------------------------------------------------------------------------------------------
A = 6378137.0
F = 1 / 298.257223563
E2 = F * (2 - F)


def geodetic(ecef):
    """ECEF (n x 3) to longitude, latitude (degrees), height above the ellipsoid (iterated)."""
    x, y, z = ecef[:, 0], ecef[:, 1], ecef[:, 2]
    lon = np.arctan2(y, x)
    p = np.hypot(x, y)
    lat = np.arctan2(z, p * (1 - E2))
    for _ in range(8):
        n = A / np.sqrt(1 - E2 * np.sin(lat) ** 2)
        h = p / np.cos(lat) - n
        lat = np.arctan2(z, p * (1 - E2 * n / (n + h)))
    n = A / np.sqrt(1 - E2 * np.sin(lat) ** 2)
    h = p / np.cos(lat) - n
    return np.degrees(lon), np.degrees(lat), h


def utm_to_lonlat(e, nn, zone, south):
    """UTM to longitude / latitude: Kruger's series (Karney 2011), well under a millimetre."""
    k0 = 0.9996
    n = F / (2 - F)
    a_ = A / (1 + n) * (1 + n ** 2 / 4 + n ** 4 / 64)
    beta = [n / 2 - 2 * n ** 2 / 3 + 37 * n ** 3 / 96, n ** 2 / 48 + n ** 3 / 15, 17 * n ** 3 / 480]
    delta = [2 * n - 2 * n ** 2 / 3 - 2 * n ** 3, 7 * n ** 2 / 3 - 8 * n ** 3 / 5, 56 * n ** 3 / 15]
    xi = (np.asarray(nn, float) - (10000000.0 if south else 0.0)) / (k0 * a_)
    eta = (np.asarray(e, float) - 500000.0) / (k0 * a_)
    xi_ = xi - sum(beta[j] * np.sin(2 * (j + 1) * xi) * np.cosh(2 * (j + 1) * eta) for j in range(3))
    eta_ = eta - sum(beta[j] * np.cos(2 * (j + 1) * xi) * np.sinh(2 * (j + 1) * eta) for j in range(3))
    chi = np.arcsin(np.sin(xi_) / np.cosh(eta_))
    lat = chi + sum(delta[j] * np.sin(2 * (j + 1) * chi) for j in range(3))
    lon0 = math.radians(zone * 6 - 183)
    lon = lon0 + np.arctan2(np.sinh(eta_), np.cos(xi_))
    return np.degrees(lon), np.degrees(lat)


# ---------------------------------------------------------------------------------------------------------------------
# Where the files are: a folder or a .3tz
# ---------------------------------------------------------------------------------------------------------------------
class Source:
    def __init__(self, path):
        self.path = path
        if path.lower().endswith('.3tz'):
            self.zip = zipfile.ZipFile(path)
            self.check_archive()
            self.base = ''
            self.tileset_name = 'tileset.json'
        else:
            self.zip = None
            import os
            self.base = os.path.dirname(os.path.abspath(path))
            self.tileset_name = os.path.basename(path)

    def read(self, name):
        if self.zip:
            return self.zip.read(name)  # (the CRC is checked as it is read)
        import os
        with open(os.path.join(self.base, name), 'rb') as f:
            return f.read()

    def check_archive(self):
        z = self.zip
        infos = z.infolist()
        if not infos or infos[-1].filename != '@3dtilesIndex1@':
            problem('3tz: the last file of the central directory is not @3dtilesIndex1@')
            return
        index = infos[-1]
        if index.compress_type != zipfile.ZIP_STORED:
            problem('3tz: the index is compressed')
        if index.comment:
            problem('3tz: the index has a comment')
        names = [i.filename for i in infos]
        if 'tileset.json' not in names:
            problem('3tz: no tileset.json at its root')
        for i in infos:
            if i.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
                problem('3tz: %s is compressed with method %d' % (i.filename, i.compress_type))
            if '.3tz' in i.filename.lower():
                problem('3tz: a name has ".3tz" in it: ' + i.filename)
        # the local headers: sizes and CRC in them (no data descriptor)
        with open(self.path, 'rb') as f:
            for i in infos:
                f.seek(i.header_offset)
                h = f.read(30)
                sig, _, flags, method, _, _, crc, csize, usize, nlen, xlen = struct.unpack('<IHHHHHIIIHH', h)
                if sig != 0x04034b50:
                    problem('3tz: no local header at %d (%s)' % (i.header_offset, i.filename))
                    continue
                name = f.read(nlen).decode('utf-8')
                if name != i.filename:
                    problem('3tz: local header name %s != %s' % (name, i.filename))
                if flags & 8 or crc != i.CRC or (csize != i.compress_size and csize != 0xFFFFFFFF) or (usize != i.file_size and usize != 0xFFFFFFFF):
                    problem('3tz: the local header of %s lacks its sizes / CRC' % i.filename)
        data = z.read(index)
        if len(data) % 24:
            problem('3tz: the index is %d bytes, not a multiple of 24' % len(data))
            return
        entries = [(data[k:k + 16], struct.unpack('<Q', data[k + 16:k + 24])[0]) for k in range(0, len(data), 24)]
        keys = [(struct.unpack('<Q', md5[:8])[0], struct.unpack('<Q', md5[8:])[0]) for md5, _ in entries]
        if keys != sorted(keys):
            problem('3tz: the index is not sorted as two little-endian 64-bit numbers')
        by_offset = {i.header_offset: i.filename for i in infos}
        listed = set()
        for md5, off in entries:
            name = by_offset.get(off)
            if name is None:
                problem('3tz: an index entry points at %d, no file there' % off)
                continue
            norm = name.replace('\\', '/').lstrip('/')
            if hashlib.md5(norm.encode('utf-8')).digest() != md5:
                problem('3tz: the index MD5 for %s is wrong' % name)
            listed.add(name)
        missing = [n for n in names[:-1] if n not in listed]
        if missing:
            problem('3tz: %d files not in the index (%s...)' % (len(missing), missing[0]))
        notes.append('3tz: %d files, index of %d entries sorted, MD5s and offsets right, stored' % (len(names) - 1, len(entries)))


# ---------------------------------------------------------------------------------------------------------------------
# Tile files
# ---------------------------------------------------------------------------------------------------------------------
SIZES = {'BYTE': 1, 'UNSIGNED_BYTE': 1, 'SHORT': 2, 'UNSIGNED_SHORT': 2, 'INT': 4, 'UNSIGNED_INT': 4, 'FLOAT': 4, 'DOUBLE': 8}
COUNTS = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}
NP = {'BYTE': '<i1', 'UNSIGNED_BYTE': '<u1', 'SHORT': '<i2', 'UNSIGNED_SHORT': '<u2', 'INT': '<i4', 'UNSIGNED_INT': '<u4', 'FLOAT': '<f4', 'DOUBLE': '<f8'}
GL = {5120: ('<i1', 1), 5121: ('<u1', 1), 5122: ('<i2', 2), 5123: ('<u2', 2), 5125: ('<u4', 4), 5126: ('<f4', 4)}


def json_part(data, start, length, what, uri):
    raw = data[start:start + length]
    if (start + length) % 8:
        problem('%s: %s JSON does not end on an 8-byte boundary' % (uri, what))
    text = raw.decode('utf-8')
    if text != text.rstrip(' ') and raw.rstrip(b' ') + b' ' * (len(raw) - len(raw.rstrip(b' '))) != raw:
        problem('%s: %s JSON padded with something other than spaces' % (uri, what))
    try:
        return json.loads(text)
    except Exception as e:
        problem('%s: %s JSON does not parse: %s' % (uri, what, e))
        return {}


def header(data, magic, uri):
    if len(data) < 28 or data[:4] != magic:
        problem('%s: not a %s tile' % (uri, magic.decode()))
        return None
    _, version, length, ftj, ftb, btj, btb = struct.unpack('<4sIIIIII', data[:28])
    if version != 1:
        problem('%s: version %d' % (uri, version))
    if length != len(data):
        problem('%s: byteLength %d but the file is %d bytes' % (uri, length, len(data)))
    if length % 8:
        problem('%s: byteLength %d is not a multiple of 8' % (uri, length))
    if ftb % 8 or btb % 8:
        problem('%s: a binary body is not a multiple of 8 bytes' % uri)
    if btj == 0 and btb != 0:
        problem('%s: a batch table binary without its JSON' % uri)
    ft = json_part(data, 28, ftj, 'feature table', uri)
    ftbin = data[28 + ftj:28 + ftj + ftb]
    bt, btbin = {}, b''
    if btj:
        bt = json_part(data, 28 + ftj + ftb, btj, 'batch table', uri)
        btbin = data[28 + ftj + ftb + btj:28 + ftj + ftb + btj + btb]
    return ft, ftbin, bt, btbin, 28 + ftj + ftb + btj + btb


def batch_property(bt, btbin, name, n, uri):
    p = bt[name]
    if isinstance(p, list):
        if len(p) != n:
            problem('%s: batch table %s has %d values, not %d' % (uri, name, len(p), n))
        return p
    size = SIZES[p['componentType']] * COUNTS[p['type']]
    off = p['byteOffset']
    if off % SIZES[p['componentType']]:
        problem('%s: batch table %s at %d, not a multiple of its component' % (uri, name, off))
    if off + size * n > len(btbin):
        problem('%s: batch table %s runs past its binary' % (uri, name))
        return None
    return np.frombuffer(btbin, dtype=NP[p['componentType']], count=n * COUNTS[p['type']], offset=off)


def read_pnts(data, uri):
    h = header(data, b'pnts', uri)
    if not h:
        return None
    ft, ftbin, bt, btbin, _ = h
    n = ft.get('POINTS_LENGTH', 0)
    if not isinstance(n, int) or n <= 0:
        problem('%s: POINTS_LENGTH %r' % (uri, n))
        return None
    pos = ft.get('POSITION')
    if not pos or pos['byteOffset'] % 4 or pos['byteOffset'] + 12 * n > len(ftbin):
        problem('%s: POSITION missing, misaligned or past the binary' % uri)
        return None
    xyz = np.frombuffer(ftbin, dtype='<f4', count=3 * n, offset=pos['byteOffset']).reshape(n, 3).astype(np.float64)
    rtc = ft.get('RTC_CENTER')
    if rtc is not None:
        if len(rtc) != 3:
            problem('%s: RTC_CENTER %r' % (uri, rtc))
        else:
            xyz = xyz + np.array(rtc, float)
    rgb = None
    if 'RGB' in ft:
        o = ft['RGB']['byteOffset']
        if o + 3 * n > len(ftbin):
            problem('%s: RGB past the binary' % uri)
        else:
            rgb = np.frombuffer(ftbin, dtype='<u1', count=3 * n, offset=o).reshape(n, 3)
    for k in ft:
        if k not in ('POINTS_LENGTH', 'POSITION', 'RGB', 'RTC_CENTER', 'POSITION_QUANTIZED', 'QUANTIZED_VOLUME_OFFSET', 'QUANTIZED_VOLUME_SCALE',
                     'RGBA', 'RGB565', 'NORMAL', 'NORMAL_OCT16P', 'BATCH_ID', 'BATCH_LENGTH', 'CONSTANT_RGBA', 'extras', 'extensions'):
            problem('%s: feature table has %s, not a pnts semantic' % (uri, k))
    props = {}
    for name in bt:
        props[name] = batch_property(bt, btbin, name, n, uri)
    return {'kind': 'pnts', 'xyz': xyz, 'rgb': rgb, 'props': props, 'count': n}


def read_b3dm(data, uri):
    h = header(data, b'b3dm', uri)
    if not h:
        return None
    ft, ftbin, bt, btbin, glb_at = h
    if glb_at % 8:
        problem('%s: the GLB starts at %d, not on an 8-byte boundary' % (uri, glb_at))
    nb = ft.get('BATCH_LENGTH')
    if not isinstance(nb, int):
        problem('%s: no BATCH_LENGTH' % uri)
        nb = 0
    names = bt.get('name') if bt else None
    if names is not None and len(names) != nb:
        problem('%s: %d names for BATCH_LENGTH %d' % (uri, len(names), nb))
    glb = data[glb_at:]
    if glb[:4] != b'glTF':
        problem('%s: no GLB' % uri)
        return None
    _, version, length = struct.unpack('<4sII', glb[:12])
    if version != 2 or length > len(glb) or length % 4:
        problem('%s: GLB version %d length %d (%d there)' % (uri, version, length, len(glb)))
    jlen, jtype = struct.unpack('<II', glb[12:20])
    if jtype != 0x4E4F534A or jlen % 4:
        problem('%s: GLB JSON chunk' % uri)
    gj = json.loads(glb[20:20 + jlen].decode('utf-8'))
    blen, btype = struct.unpack('<II', glb[20 + jlen:28 + jlen])
    if btype != 0x004E4942 or blen % 4:
        problem('%s: GLB BIN chunk' % uri)
    binc = glb[28 + jlen:28 + jlen + blen]
    if 12 + 8 + jlen + 8 + blen != length:
        problem('%s: GLB length %d, its chunks %d' % (uri, length, 28 + jlen + blen))
    if gj.get('asset', {}).get('version') != '2.0':
        problem('%s: glTF asset.version %r' % (uri, gj.get('asset')))
    if gj.get('buffers', [{}])[0].get('byteLength', -1) > len(binc):
        problem('%s: buffer 0 longer than the BIN chunk' % uri)
    views = gj['bufferViews']
    for k, v in enumerate(views):
        if v.get('byteOffset', 0) + v['byteLength'] > len(binc):
            problem('%s: bufferView %d past the buffer' % (uri, k))

    def accessor(i):
        a = gj['accessors'][i]
        v = views[a['bufferView']]
        dt, size = GL[a['componentType']]
        n = a['count'] * COUNTS[a['type']]
        off = v.get('byteOffset', 0) + a.get('byteOffset', 0)
        if off % size:
            problem('%s: accessor %d misaligned' % (uri, i))
        if a.get('byteOffset', 0) + n * size > v['byteLength']:
            problem('%s: accessor %d past its bufferView' % (uri, i))
        arr = np.frombuffer(binc, dtype=dt, count=n, offset=off)
        if 'min' in a:
            got_min = arr.reshape(-1, COUNTS[a['type']]).min(axis=0)
            got_max = arr.reshape(-1, COUNTS[a['type']]).max(axis=0)
            if not (np.allclose(got_min, a['min'], atol=0) and np.allclose(got_max, a['max'], atol=0)):
                problem('%s: accessor %d min / max not those of its data' % (uri, i))
        return arr.reshape(-1, COUNTS[a['type']]) if COUNTS[a['type']] > 1 else arr

    # the node's move (glTF axes), then y up -> z up: (x, y, z) -> (x, -z, y)
    node = gj['nodes'][gj['scenes'][gj.get('scene', 0)]['nodes'][0]]
    t = np.array(node.get('translation', [0, 0, 0]), float)
    if 'matrix' in node or 'rotation' in node or 'scale' in node:
        notes.append('%s: node has more than a translation (not applied here)' % uri)
    images = {}
    try:
        from PIL import Image
    except ImportError:
        Image = None
    corners, colours, triangles = [], [], 0
    for prim in gj['meshes'][node['mesh']]['primitives']:
        if prim.get('mode', 4) != 4:
            problem('%s: a primitive that is not triangles' % uri)
        pos = accessor(prim['attributes']['POSITION']).astype(np.float64)
        npos = len(pos)
        idx = accessor(prim['indices']).astype(np.int64)
        if len(idx) % 3 or (len(idx) and (idx.max() >= npos or idx.min() < 0)):
            problem('%s: indices out of range' % uri)
        triangles += len(idx) // 3
        if '_BATCHID' in prim['attributes']:
            b = accessor(prim['attributes']['_BATCHID'])
            if len(b) != npos or (len(b) and (b.max() >= nb or b.min() < 0 or np.any(b != np.round(b)))):
                problem('%s: _BATCHID not 0..BATCH_LENGTH-1 on every corner' % uri)
        elif nb > 0:
            problem('%s: BATCH_LENGTH %d but no _BATCHID' % (uri, nb))
        if 'NORMAL' in prim['attributes']:
            nrm = accessor(prim['attributes']['NORMAL']).astype(np.float64)
            if len(nrm) != npos or (len(nrm) and np.abs(np.linalg.norm(nrm, axis=1) - 1).max() > 0.0005):
                problem('%s: NORMAL not one unit vector a corner' % uri)
        uv = accessor(prim['attributes']['TEXCOORD_0']) if 'TEXCOORD_0' in prim['attributes'] else None
        if uv is not None and len(uv) != npos:
            problem('%s: TEXCOORD_0 count' % uri)
        col = np.full((npos, 3), 200, np.uint8)
        mat = gj['materials'][prim['material']] if 'material' in prim else {}
        tex = mat.get('pbrMetallicRoughness', {}).get('baseColorTexture')
        if tex is not None and uv is not None and Image is not None:
            src = gj['textures'][tex['index']]['source']
            if src not in images:
                im = gj['images'][src]
                v = views[im['bufferView']]
                raw = binc[v.get('byteOffset', 0):v.get('byteOffset', 0) + v['byteLength']]
                pic = Image.open(io.BytesIO(raw))
                fmt = {'JPEG': 'image/jpeg', 'PNG': 'image/png'}.get(pic.format)
                if fmt != im.get('mimeType'):
                    problem('%s: image %d is %s, mimeType %s' % (uri, src, pic.format, im.get('mimeType')))
                images[src] = np.asarray(pic.convert('RGB'))
            pic = images[src]
            hgt, wid = pic.shape[:2]
            px = np.clip((np.mod(uv[:, 0], 1.0) * wid).astype(int), 0, wid - 1)
            py = np.clip((np.mod(uv[:, 1], 1.0) * hgt).astype(int), 0, hgt - 1)
            col = pic[py, px]
        p = pos + t
        corners.append(np.stack([p[:, 0], -p[:, 2], p[:, 1]], axis=1))
        colours.append(col)
    xyz = np.concatenate(corners) if corners else np.zeros((0, 3))
    rgb = np.concatenate(colours) if colours else np.zeros((0, 3), np.uint8)
    return {'kind': 'b3dm', 'xyz': xyz, 'rgb': rgb, 'count': triangles, 'batch': nb, 'names': names or [], 'images': len(images)}


# ---------------------------------------------------------------------------------------------------------------------
# The tree
# ---------------------------------------------------------------------------------------------------------------------
def box_of(tile, uri):
    bv = tile.get('boundingVolume', {})
    if 'box' not in bv or len(bv['box']) != 12:
        problem('%s: no box bounding volume' % uri)
        return None
    b = np.array(bv['box'], float)
    return b[:3], b[3:].reshape(3, 3)  # centre, half axes (rows)


def inside(xyz, box, tol=0.002):
    c, axes = box
    d = xyz - c
    for ax in axes:
        L = np.linalg.norm(ax)
        if L == 0:
            continue
        proj = d @ (ax / L)
        if np.any(np.abs(proj) > L + tol):
            return False
    return True


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__ if __doc__ else 'check_3dtiles.py <tileset.json | file.3tz> [--utm 49N e0 e1 n0 n1] [--picture top.png]')
        return 2
    path = args[0]
    utm = None
    picture = None
    if '--utm' in args:
        k = args.index('--utm')
        z = args[k + 1]
        utm = (int(z[:-1]), z[-1].upper() == 'S', [float(v) for v in args[k + 2:k + 6]])
    if '--picture' in args:
        picture = args[args.index('--picture') + 1]
    las_extent = None
    if '--las' in args and utm:
        # every point of the LAS the tiles were made from, turned to longitude / latitude here: the extents must agree
        lp = args[args.index('--las') + 1]
        with open(lp, 'rb') as f:
            hd = f.read(375)
            start = struct.unpack('<I', hd[96:100])[0]
            reclen = struct.unpack('<H', hd[105:107])[0]
            count = struct.unpack('<I', hd[107:111])[0] or struct.unpack('<Q', hd[247:255])[0]
            sx, sy, sz, ox, oy, oz = struct.unpack('<6d', hd[131:179])
            f.seek(start)
            raw = np.frombuffer(f.read(count * reclen), dtype=np.uint8).reshape(count, reclen)
        X = raw[:, 0:4].copy().view('<i4').ravel() * sx + ox
        Y = raw[:, 4:8].copy().view('<i4').ravel() * sy + oy
        Z = raw[:, 8:12].copy().view('<i4').ravel() * sz + oz
        llon, llat = utm_to_lonlat(X, Y, utm[0], utm[1])
        las_extent = (llon.min(), llon.max(), llat.min(), llat.max(), Z.min(), Z.max(), count)
    src = Source(path)
    ts = json.loads(src.read(src.tileset_name).decode('utf-8'))
    if ts.get('asset', {}).get('version') not in ('1.0', '1.1'):
        problem('asset.version %r' % ts.get('asset'))
    for k in ts:
        if k not in ('asset', 'properties', 'geometricError', 'root', 'extensionsUsed', 'extensionsRequired', 'extras', 'schema', 'schemaUri',
                     'statistics', 'groups', 'metadata', 'extensions'):
            problem('tileset has %s, not a tileset property' % k)
    root = ts['root']
    if root.get('refine') not in ('ADD', 'REPLACE'):
        problem('root refine %r' % root.get('refine'))
    if not isinstance(ts.get('geometricError'), (int, float)) or ts['geometricError'] < root.get('geometricError', 0):
        problem('tileset geometricError %r below the root\'s %r' % (ts.get('geometricError'), root.get('geometricError')))
    M = np.array(root.get('transform', np.eye(4).ravel().tolist()), float).reshape(4, 4).T  # (column-major)
    if len(root.get('transform', [])) not in (0, 16):
        problem('root transform has %d numbers' % len(root['transform']))
    stats = {'pnts': 0, 'b3dm': 0, 'points': 0, 'triangles': 0, 'tiles': 0, 'levels': 0, 'images': 0}
    leaves = []
    all_world = []

    def walk(tile, ancestors, parent_error, depth, refine):
        stats['tiles'] += 1
        stats['levels'] = max(stats['levels'], depth + 1)
        uri = tile.get('content', {}).get('uri', '(no content)')
        if 'transform' in tile and depth > 0:
            problem('%s: a child tile has its own transform (not expected from Leica)' % uri)
        ge = tile.get('geometricError')
        if not isinstance(ge, (int, float)) or ge < 0:
            problem('%s: geometricError %r' % (uri, ge))
        elif parent_error is not None and ge > parent_error + 1e-9:
            problem('%s: geometricError %.3f above its parent\'s %.3f' % (uri, ge, parent_error))
        box = box_of(tile, uri)
        refine = tile.get('refine', refine)
        content = None
        if 'content' in tile:
            data = src.read(tile['content']['uri'])
            magic = data[:4]
            content = read_pnts(data, uri) if magic == b'pnts' else read_b3dm(data, uri) if magic == b'b3dm' else None
            if content is None and magic not in (b'pnts', b'b3dm'):
                problem('%s: content %r not pnts / b3dm' % (uri, magic))
            if content is not None:
                stats[content['kind']] += 1
                stats['points' if content['kind'] == 'pnts' else 'triangles'] += content['count']
                stats['images'] += content.get('images', 0)
                xyz = content['xyz']
                if box is not None and len(xyz) and not inside(xyz, box):
                    problem('%s: content outside its own bounding box' % uri)
                for a in ancestors:
                    if len(xyz) and not inside(xyz, a):
                        problem('%s: content outside an ancestor\'s bounding box' % uri)
                        break
                world = (np.c_[xyz, np.ones(len(xyz))] @ M.T)[:, :3]
                if len(world):
                    lo_, la_, h_ = geodetic(world)  # (every point / corner: the extent exactly)
                    all_world.append(np.array([[lo_.min(), la_.min(), h_.min()], [lo_.max(), la_.max(), h_.max()]]))
                if not tile.get('children') or refine == 'ADD':
                    if not tile.get('children') or content['kind'] == 'pnts':
                        leaves.append((world, content['rgb']))
        for child in tile.get('children', []):
            walk(child, ancestors + ([box] if box is not None else []), ge if isinstance(ge, (int, float)) else None, depth + 1, refine)

    walk(root, [], None, 0, root.get('refine'))
    extent = np.concatenate(all_world) if all_world else np.zeros((0, 3))
    lon, lat, h = extent[:, 0], extent[:, 1], extent[:, 2]
    print('TILESET %s: 3D Tiles %s, %d tiles (%d pnts, %d b3dm), %d levels, %d points, %d triangles, %d pictures, root refine %s' % (
        path, ts['asset'].get('version'), stats['tiles'], stats['pnts'], stats['b3dm'], stats['levels'], stats['points'], stats['triangles'],
        stats['images'], root.get('refine')))
    if len(lon):
        print('PLACE: longitude %.7f .. %.7f, latitude %.7f .. %.7f, height above the ellipsoid %.3f .. %.3f m' % (lon.min(), lon.max(), lat.min(), lat.max(), h.min(), h.max()))
    if utm:
        zone, south, (e0, e1, n0, n1) = utm
        ce = np.array([e0, e1, e1, e0]); cn = np.array([n0, n0, n1, n1])
        ulon, ulat = utm_to_lonlat(ce, cn, zone, south)
        print('EXPECTED (UTM %d%s box, own formulas): longitude %.6f .. %.6f, latitude %.6f .. %.6f' % (zone, 'S' if south else 'N', ulon.min(), ulon.max(), ulat.min(), ulat.max()))
        if len(lon):
            # (metres: the tiles' extent against the box's)
            mlat = 111320.0
            mlon = 111320.0 * math.cos(math.radians(lat.mean()))
            d = [(lon.min() - ulon.min()) * mlon, (lon.max() - ulon.max()) * mlon, (lat.min() - ulat.min()) * mlat, (lat.max() - ulat.max()) * mlat]
            print('DIFFERENCE west %.3f m, east %.3f m, south %.3f m, north %.3f m (the tiles\' extent against the box turned here; '
                  'a UTM box\'s corners are slightly outside a scan\'s extent in longitude / latitude)' % tuple(d))
    if las_extent and len(lon):
        mlat = 111320.0
        mlon = 111320.0 * math.cos(math.radians(lat.mean()))
        e = las_extent
        d = [(lon.min() - e[0]) * mlon, (lon.max() - e[1]) * mlon, (lat.min() - e[2]) * mlat, (lat.max() - e[3]) * mlat, h.min() - e[4], h.max() - e[5]]
        print('LAS (%d points turned here): longitude %.7f .. %.7f, latitude %.7f .. %.7f, height %.3f .. %.3f' % (e[6], e[0], e[1], e[2], e[3], e[4], e[5]))
        print('LAS DIFFERENCE west %.4f m, east %.4f m, south %.4f m, north %.4f m, lowest %.4f m, highest %.4f m' % tuple(d))
        if max(abs(v) for v in d) > 0.01:
            problem('the tiles are not where the LAS points are (more than 1 cm off)')
    for n in notes:
        print('NOTE ' + n)
    if picture and leaves:
        from PIL import Image, ImageDraw
        W = 1400
        allp = np.concatenate([w for w, _ in leaves])
        allc = np.concatenate([c if c is not None else np.full((len(w), 3), 255, np.uint8) for w, c in leaves])
        lo_, la_, _ = geodetic(allp)
        x0, x1, y0, y1 = lo_.min(), lo_.max(), la_.min(), la_.max()
        if utm:
            x0, x1, y0, y1 = min(x0, ulon.min()), max(x1, ulon.max()), min(y0, ulat.min()), max(y1, ulat.max())
        kx = math.cos(math.radians(0.5 * (y0 + y1)))
        sx = (x1 - x0) * kx
        sy = (y1 - y0)
        s = (W - 40) / max(sx, sy, 1e-12)
        H = int(sy * s) + 40
        img = Image.new('RGB', (int(sx * s) + 40, H), (24, 24, 24))
        px = np.clip(((lo_ - x0) * kx * s + 20).astype(int), 0, img.width - 1)
        py = np.clip((H - 20 - (la_ - y0) * s).astype(int), 0, H - 1)
        arr = np.asarray(img).copy()
        order = np.argsort(_)  # (higher last: roofs over the ground)
        arr[py[order], px[order]] = allc[order]
        img = Image.fromarray(arr)
        if utm:
            dr = ImageDraw.Draw(img)
            bx = ((ulon - x0) * kx * s + 20)
            by = (H - 20 - (ulat - y0) * s)
            dr.polygon(list(zip(bx.tolist(), by.tolist())), outline=(255, 60, 60))
        img.save(picture)
        print('PICTURE ' + picture)
    if problems:
        print('PROBLEMS (%d):' % len(problems))
        for p in problems[:60]:
            print('  ' + p)
        return 1
    print('OK: no problems found')
    return 0


if __name__ == '__main__':
    sys.exit(main())
