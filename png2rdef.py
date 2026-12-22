#!/usr/bin/env python3
import sys, zlib, struct
from collections import Counter

def read_png(path):
    with open(path, 'rb') as f:
        data = f.read()
    assert data[:8] == b'\x89PNG\r\n\x1a\n', "Nieprawidłowy plik PNG"
    pos = 8
    idat = bytearray()
    w = h = bit_depth = color_type = 0
    palette = []
    trns = b''
    while pos < len(data):
        length, ctype = struct.unpack('>I4s', data[pos:pos+8])
        chunk = data[pos+8:pos+8+length]
        pos += 12 + length
        if ctype == b'IHDR':
            w, h, bit_depth, color_type, _, _, _ = struct.unpack('>IIBBBBB', chunk)
        elif ctype == b'PLTE':
            palette = [chunk[i:i+3] for i in range(0, len(chunk), 3)]
        elif ctype == b'tRNS':
            trns = chunk
        elif ctype == b'IDAT':
            idat.extend(chunk)
        elif ctype == b'IEND':
            break

    raw = zlib.decompress(bytes(idat))
    bpp = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[color_type]
    stride = (w * bit_depth * bpp + 7) // 8
    recon = bytearray()
    prev = bytearray(stride)
    idx = 0

    def paeth(a, b, c):
        p = a + b - c
        pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
        return a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)

    for _ in range(h):
        ftype = raw[idx]
        row = bytearray(raw[idx+1:idx+1+stride])
        idx += 1 + stride
        if ftype == 1:
            for i in range(bpp, stride): row[i] = (row[i] + row[i - bpp]) & 0xff
        elif ftype == 2:
            for i in range(stride): row[i] = (row[i] + prev[i]) & 0xff
        elif ftype == 3:
            for i in range(stride):
                a = row[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + ((a + prev[i]) >> 1)) & 0xff
        elif ftype == 4:
            for i in range(stride):
                a = row[i - bpp] if i >= bpp else 0
                b = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + paeth(a, b, c)) & 0xff
        recon.extend(row)
        prev = row

    pixels = []
    for y in range(h):
        for x in range(w):
            if color_type == 6:
                o = (y * stride) + x * 4
                pixels.append((recon[o], recon[o+1], recon[o+2], recon[o+3]))
            elif color_type == 2:
                o = (y * stride) + x * 3
                pixels.append((recon[o], recon[o+1], recon[o+2], 255))
            elif color_type == 3:
                o = y * stride + (x * bit_depth) // 8
                shift = 8 - bit_depth - ((x * bit_depth) % 8)
                pi = (recon[o] >> shift) & ((1 << bit_depth) - 1)
                r, g, b = palette[pi]
                a = trns[pi] if pi < len(trns) else 255
                pixels.append((r, g, b, a))
            elif color_type == 0:
                o = y * stride + (x * bit_depth) // 8
                shift = 8 - bit_depth - ((x * bit_depth) % 8)
                v = ((recon[o] >> shift) & ((1 << bit_depth) - 1)) * (255 // ((1 << bit_depth) - 1))
                pixels.append((v, v, v, 255))
    return w, h, pixels

def encode_coord(val):
    if abs(val - round(val)) < 1e-6 and -32 <= round(val) <= 95:
        return bytes([int(round(val)) + 32])
    v = int(round((val + 128.0) * 102.0))
    return struct.pack('>H', 0x8000 | (v & 0x7fff))

def build_hvif(w, h, pixels):
    opaque = [p for p in pixels if p[3] >= 128]
    bg_color = Counter(opaque).most_common(1)[0][0] if opaque else None

    min_x, min_y, max_x, max_y = w, h, 0, 0
    has_transparency = False
    for y in range(h):
        for x in range(w):
            _, _, _, a = pixels[y * w + x]
            if a >= 128:
                min_x, min_y = min(min_x, x), min(min_y, y)
                max_x, max_y = max(max_x, x + 1), max(max_y, y + 1)
            else:
                has_transparency = True

    visited = [False] * (w * h)
    color_rects = {}

    use_single_bg = (bg_color is not None and not has_transparency)
    if use_single_bg:
        color_rects[bg_color] = [(min_x, min_y, max_x, max_y)]

    for y in range(h):
        for x in range(w):
            if visited[y * w + x]:
                continue
            c = pixels[y * w + x]
            if c[3] < 128 or (use_single_bg and c == bg_color):
                visited[y * w + x] = True
                continue

            x1 = x + 1
            while x1 < w and not visited[y * w + x1] and pixels[y * w + x1] == c:
                x1 += 1

            y1 = y + 1
            while y1 < h:
                ok = True
                for xx in range(x, x1):
                    if visited[y1 * w + xx] or pixels[y1 * w + xx] != c:
                        ok = False
                        break
                if not ok:
                    break
                y1 += 1

            for yy in range(y, y1):
                for xx in range(x, x1):
                    visited[yy * w + xx] = True

            color_rects.setdefault(c, []).append((x, y, x1, y1))

    styles = []
    all_paths = []
    shapes = []
    sx, sy = 64.0 / w, 64.0 / h

    for color, rects in color_rects.items():
        if len(styles) >= 255 or len(all_paths) >= 255:
            break
        style_idx = len(styles)
        styles.append(color)
        path_indices = []
        for rect in rects:
            if len(all_paths) >= 255:
                break
            path_indices.append(len(all_paths))
            all_paths.append(rect)
        if path_indices:
            shapes.append((style_idx, path_indices))

    out = bytearray(b'ncif')

    out.append(len(styles))
    for (r, g, b, a) in styles:
        if a == 255:
            out.append(0x03)
            out.extend([r, g, b])
        else:
            out.append(0x01)
            out.extend([r, g, b, a])

    out.append(len(all_paths))
    for (rx0, ry0, rx1, ry1) in all_paths:
        out.append(0x0A)
        out.append(4)
        x0, y0 = rx0 * sx, ry0 * sy
        x1, y1 = rx1 * sx, ry1 * sy
        for cx, cy in [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]:
            out.extend(encode_coord(cx))
            out.extend(encode_coord(cy))

    out.append(len(shapes))
    for style_idx, path_indices in shapes:
        out.append(0x0A)
        out.append(style_idx)
        out.append(len(path_indices))
        out.extend(path_indices)
        out.append(0x00)

    print(f"Prostokąty 2D: {len(all_paths)}/255, Kolory: {len(styles)}")
    return bytes(out)

if __name__ == '__main__':
    args = sys.argv[1:]
    in_png = args.pop(0) if args else "assets/icons/loderunner2.png"
    out_rdef = args.pop(0) if args else "loderunner2_qt.rdef"

    w, h, px = read_png(in_png)
    hvif = build_hvif(w, h, px)
    hex_str = ''.join(f'{b:02X}' for b in hvif)
    lines = [f'\t$"{hex_str[i:i+64]}"' for i in range(0, len(hex_str), 64)]
    with open(out_rdef, 'w') as f:
        f.write('resource vector_icon {\n')
        f.write('\n'.join(lines) + '\n};\n')
        f.write('resource app_signature "application/x-vnd.loderunner2";\n')
        f.write('resource app_version {\n\tmajor = 1,\n\tmiddle = 2,\n\tminor = 0,\n\tvariety = B_APPV_BETA,\n\tinternal = 2,\n\tshort_info = "1.2b2",\n\tlong_info = "Lode Runner/2 (Qt6 + SDL2)"\n};\n')
    print(f"Wygenerowano: {out_rdef} ({len(hvif)} bajtów HVIF)")
