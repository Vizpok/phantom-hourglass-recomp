"""Lectura de archivos de la ROM de DS: NitroFS, LZ77 (0x10), NARC, NCGR/NCLR/NCER, y armado de sprites a PNG.
Solo lee la ROM del usuario; lo que produce no se distribuye.
"""
import struct


def nitrofs(rom):
    fnt_off, fnt_size, fat_off, fat_size = struct.unpack_from('<IIII', rom, 0x40)
    fat = [struct.unpack_from('<II', rom, fat_off + i * 8) for i in range(fat_size // 8)]
    files = {}

    def walk(dir_id, path):
        sub_off, first_file, _ = struct.unpack_from('<IHH', rom, fnt_off + (dir_id & 0xFFF) * 8)
        p, fid = fnt_off + sub_off, first_file
        while True:
            t = rom[p]; p += 1
            if t == 0:
                break
            name = rom[p:p + (t & 0x7F)].decode('latin-1'); p += t & 0x7F
            if t & 0x80:
                sub = struct.unpack_from('<H', rom, p)[0]; p += 2
                walk(sub, path + name + '/')
            else:
                s, e = fat[fid]
                files[path + name] = rom[s:e]
                fid += 1
    walk(0xF000, '/')
    return files


def lz10(data):
    if data[0] != 0x10:
        return data
    size = data[1] | (data[2] << 8) | (data[3] << 16)
    out = bytearray()
    p = 4
    while len(out) < size:
        flags = data[p]; p += 1
        for bit in range(8):
            if len(out) >= size:
                break
            if flags & (0x80 >> bit):
                b1, b2 = data[p], data[p + 1]; p += 2
                length = (b1 >> 4) + 3
                disp = ((b1 & 0xF) << 8 | b2) + 1
                for _ in range(length):
                    out.append(out[-disp])
            else:
                out.append(data[p]); p += 1
    return bytes(out)


def narc(data):
    """Archivos de un NARC: lista de bytes (los NARC de Nintendo casi nunca tienen nombres utiles)."""
    assert data[:4] == b'NARC'
    p = struct.unpack_from('<H', data, 0xC)[0]
    assert data[p:p + 4] == b'BTAF'
    btaf_size, count = struct.unpack_from('<IH', data, p + 4)
    entries = [struct.unpack_from('<II', data, p + 12 + i * 8) for i in range(count)]
    p += btaf_size
    assert data[p:p + 4] == b'BTNF'
    p += struct.unpack_from('<I', data, p + 4)[0]
    assert data[p:p + 4] == b'GMIF'
    base = p + 8
    return [data[base + s:base + e] for s, e in entries]


def nclr(data):
    """Paleta: lista de (r, g, b)."""
    p = data.find(b'TTLP')
    depth, _, size, off = struct.unpack_from('<IIII', data, p + 8)
    raw = data[p + 8 + off: p + 8 + off + size]
    cols = []
    for i in range(0, len(raw), 2):
        c = raw[i] | raw[i + 1] << 8
        cols.append(((c & 31) * 255 // 31, ((c >> 5) & 31) * 255 // 31, ((c >> 10) & 31) * 255 // 31))
    return cols


def ncgr(data):
    """Tiles: (bpp, tiles como listas de 64 indices, ancho y alto en tiles, si es mapa de bits)."""
    p = data.find(b'RAHC')
    h_tiles, w_tiles, depth, _, _, mapping, size, off = struct.unpack_from('<HHIHHIII', data, p + 8)
    bpp = 4 if depth == 3 else 8
    raw = data[p + 8 + off: p + 8 + off + size]
    tiles = []
    tsize = 32 if bpp == 4 else 64
    for t in range(len(raw) // tsize):
        chunk = raw[t * tsize:(t + 1) * tsize]
        if bpp == 4:
            px = []
            for b in chunk:
                px += [b & 15, b >> 4]
        else:
            px = list(chunk)
        tiles.append(px)
    return bpp, tiles, w_tiles, h_tiles, mapping


def ncer_mapping(data):
    """Modo de mapeo 1D de las celdas: 0 = 32 KB (sin desplazar), 1 = 64 KB, 2 = 128 KB, 3 = 256 KB."""
    p = data.find(b'KBEC')
    return struct.unpack_from('<I', data, p + 16)[0]


def ncer(data):
    """Celdas (sprites armados): lista de celdas, cada una lista de OAM (attr0, attr1, attr2)."""
    p = data.find(b'KBEC')
    count, ext = struct.unpack_from('<HH', data, p + 8)
    cell_off = struct.unpack_from('<I', data, p + 12)[0]
    base = p + 8 + cell_off
    stride = 16 if ext == 1 else 8
    cells = []
    oam_base = base + count * stride
    for i in range(count):
        n_oam, _, oam_off = struct.unpack_from('<HHI', data, base + i * stride)
        oams = []
        for k in range(n_oam):
            a0, a1, a2 = struct.unpack_from('<HHH', data, oam_base + oam_off + k * 6)
            oams.append((a0, a1, a2))
        cells.append(oams)
    return cells


SIZES = {(0, 0): (8, 8), (0, 1): (16, 16), (0, 2): (32, 32), (0, 3): (64, 64),
         (1, 0): (16, 8), (1, 1): (32, 8), (1, 2): (32, 16), (1, 3): (64, 32),
         (2, 0): (8, 16), (2, 1): (8, 32), (2, 2): (16, 32), (2, 3): (32, 64)}


def render_cell(oams, bpp, tiles, palette, mapping_shift):
    """Una celda a imagen RGBA (PIL): junta sus OAM como lo haria la DS (tiles 1D)."""
    from PIL import Image
    parts = []
    for a0, a1, a2 in oams:
        y = a0 & 0xFF
        y = y - 256 if y >= 128 else y
        x = a1 & 0x1FF
        x = x - 512 if x >= 256 else x
        w, h = SIZES.get(((a0 >> 14) & 3, (a1 >> 14) & 3), (8, 8))
        parts.append((x, y, w, h, a0, a1, a2))
    if not parts:
        return None
    x0 = min(p[0] for p in parts); y0 = min(p[1] for p in parts)
    x1 = max(p[0] + p[2] for p in parts); y1 = max(p[1] + p[3] for p in parts)
    img = Image.new('RGBA', (x1 - x0, y1 - y0), (0, 0, 0, 0))
    px = img.load()
    for x, y, w, h, a0, a1, a2 in reversed(parts):  # (el primer OAM queda encima)
        tile = (a2 & 0x3FF) << mapping_shift
        if bpp == 8:
            tile //= 2
        pal = (a2 >> 12) & 15
        hflip = not (a0 & 0x100) and (a1 >> 12) & 1
        vflip = not (a0 & 0x100) and (a1 >> 13) & 1
        tw = w // 8
        for ty in range(h // 8):
            for tx in range(tw):
                ti = tile + ty * tw + tx
                if ti >= len(tiles):
                    continue
                t = tiles[ti]
                for yy in range(8):
                    for xx in range(8):
                        c = t[yy * 8 + xx]
                        if c == 0:
                            continue
                        idx = c + (pal * 16 if bpp == 4 else 0)
                        if idx >= len(palette):
                            continue
                        dx = tx * 8 + xx; dy = ty * 8 + yy
                        if hflip: dx = w - 1 - dx
                        if vflip: dy = h - 1 - dy
                        px[x - x0 + dx, y - y0 + dy] = palette[idx] + (255,)
    return img


def narc_sprites(narc_bytes):
    """Todas las celdas de un NARC de interfaz (usa su primer NCLR, NCGR y NCER)."""
    subs = narc(narc_bytes)
    pal = next((nclr(s) for s in subs if s[:4] == b'RLCN'), None)
    chr_ = next((ncgr(s) for s in subs if s[:4] == b'RGCN'), None)
    cer = next((s for s in subs if s[:4] == b'RECN'), None)
    if not (pal and chr_ and cer):
        return []
    bpp, tiles, _, _, _ = chr_
    shift = ncer_mapping(cer)
    return [render_cell(c, bpp, tiles, pal, shift) for c in ncer(cer)]
