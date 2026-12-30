#!/usr/bin/env python3
"""Megler's own capsule pictures, the fallback when the phone's cannot be read: tools/capsule-png.py [out-folder]

BlackBerry 10's sys.dialogservice has the capsule's four pictures (images/keyboard/shift.png, shift_locked.png, alt.png,
alt_locked.png, 74x84), and the player reads them from the phone at run time (app/bb10/capsule.c). This script draws
Megler's own stand-in for them -- a rounded square, an up arrow for Shift and the letters ALT for Alt, in the same 74x84
box and colours -- so nothing of BlackBerry's is bundled in the tree or the package. It writes the four PNGs and
app/bb10/capsule_png.h (the C arrays the player falls back to).
"""
import os, struct, sys, zlib

W, H = 74, 84
SS = 4
DARK = (0, 0, 0)
BLUE = (0, 146, 204)
WHITE = (255, 255, 255)

FONT = {
    'A': [".###.", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"],
    'L': ["#....", "#....", "#....", "#....", "#....", "#....", "#####"],
    'T': ["#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."],
}


def in_round_rect(x, y, x0, y0, x1, y1, r):
    if x < x0 or x > x1 or y < y0 or y > y1:
        return False
    cx = min(max(x, x0 + r), x1 - r)
    cy = min(max(y, y0 + r), y1 - r)
    return (x - cx) ** 2 + (y - cy) ** 2 <= r * r + 0.0001


ARROW = [(42.5, 38.0), (42.5, 26.5), (37.5, 26.5), (46.0, 15.0), (54.5, 26.5), (49.5, 26.5), (49.5, 38.0)]


def near_segment(px, py, ax, ay, bx, by, r):
    dx, dy = bx - ax, by - ay
    l2 = dx * dx + dy * dy
    t = 0.0 if l2 == 0 else max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / l2))
    qx, qy = ax + t * dx, ay + t * dy
    return (px - qx) ** 2 + (py - qy) ** 2 <= r * r


def in_arrow(x, y):
    pts = ARROW + [ARROW[0]]
    for i in range(len(pts) - 1):
        if near_segment(x, y, pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1], 1.25):
            return True
    return False


def in_text(x, y, text):
    scale, top, left, gap = 2, 21, 30, 1
    for k, ch in enumerate(text):
        gx = left + k * (5 * scale + gap)
        for gy, row in enumerate(FONT[ch]):
            for cx, c in enumerate(row):
                if c == '#' and gx + cx * scale <= x < gx + (cx + 1) * scale and top + gy * scale <= y < top + (gy + 1) * scale:
                    return True
    return False


def body_alpha(y):
    if y <= 50:
        return 204
    return int(round(204 * max(0.2, 1.0 - (y - 50) * 0.11)))


def draw(body_rgb, symbol_rgb, symbol):
    px = [[(0, 0, 0, 0)] * W for _ in range(H)]
    for y in range(H):
        for x in range(W):
            sr = sg = sb = sa = 0
            for sy in range(SS):
                for sx in range(SS):
                    fx = x + (sx + 0.5) / SS
                    fy = y + (sy + 0.5) / SS
                    if symbol(fx, fy):
                        r, g, b, a = symbol_rgb[0], symbol_rgb[1], symbol_rgb[2], 255
                    elif in_round_rect(fx, fy, 25, 8, 66, 58, 7):
                        r, g, b, a = body_rgb[0], body_rgb[1], body_rgb[2], body_alpha(fy)
                    else:
                        continue
                    sr += r * a
                    sg += g * a
                    sb += b * a
                    sa += a
            if sa:
                px[y][x] = (int(round(sr / sa)), int(round(sg / sa)), int(round(sb / sa)), int(round(sa / (SS * SS))))
    return px


def png(px):
    raw = bytearray()
    for y in range(H):
        raw.append(0)
        for x in range(W):
            raw += bytes(px[y][x])

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)

    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 6, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(bytes(raw), 9)) + chunk(b'IEND', b''))


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'build', 'capsule')
    os.makedirs(out, exist_ok=True)
    pics = [
        ('shift', DARK, BLUE, in_arrow),
        ('shift_locked', BLUE, WHITE, in_arrow),
        ('alt', DARK, WHITE, lambda x, y: in_text(x, y, 'ALT')),
        ('alt_locked', BLUE, WHITE, lambda x, y: in_text(x, y, 'ALT')),
    ]
    arrays = []
    for name, body, sym, fn in pics:
        data = png(draw(body, sym, fn))
        with open(os.path.join(out, name + '.png'), 'wb') as f:
            f.write(data)
        arrays.append((name, data))
        print('%s.png: %d bytes' % (name, len(data)))
    header = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'app', 'bb10', 'capsule_png.h')
    with open(header, 'w', newline='\n') as f:
        f.write('/* Megler\'s own capsule pictures (tools/capsule-png.py), the fallback for the phone\'s own: a rounded square with an\n'
                ' * up arrow for Shift or the letters ALT for Alt, 74x84. BlackBerry 10\'s sys.dialogservice images/keyboard/*.png are\n'
                ' * read from the phone at run time (capsule.c); nothing of BlackBerry\'s is in this file. */\n')
        f.write('#ifndef MEGLER_BB10_CAPSULE_PNG_H\n#define MEGLER_BB10_CAPSULE_PNG_H\n')
        for name, data in arrays:
            f.write('\nstatic const unsigned char cap_%s_png[%d] = {\n' % (name, len(data)))
            for i in range(0, len(data), 16):
                f.write('    ' + ','.join('0x%02x' % b for b in data[i:i + 16]) + ',\n')
            f.write('};\n')
        f.write('\n#endif\n')
    print(header)


if __name__ == '__main__':
    main()
