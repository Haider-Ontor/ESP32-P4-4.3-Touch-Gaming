"""Generate anti-aliased chess piece sprites for main/chess_pieces.h.

Each piece is a stack of layers drawn back to front. A layer is a union of shapes
(circles, rounded boxes, polygons, strokes) that gets a fill and a dark outline,
so overlapping parts (collar over body, ball on top) keep their own outlines.
Shapes live in a 100 x 100 box, y down. Run:  python tools/gen_chess_pieces.py [preview.png]
"""
import math, struct, sys, zlib, os

# ---------------- signed distance primitives ----------------
def circle(cx, cy, r):
    return lambda x, y: math.hypot(x - cx, y - cy) - r

def rbox(x0, y0, x1, y1, r):
    cx, cy, hx, hy = (x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2 - r, (y1 - y0) / 2 - r
    def f(x, y):
        qx, qy = abs(x - cx) - hx, abs(y - cy) - hy
        return math.hypot(max(qx, 0), max(qy, 0)) + min(max(qx, qy), 0) - r
    return f

def ellipse(cx, cy, rx, ry):
    def f(x, y):   # approximate, good enough for gentle shapes
        k = math.hypot((x - cx) / rx, (y - cy) / ry)
        return (k - 1) * min(rx, ry)
    return f

def poly(pts, round_r=0.0):
    n = len(pts)
    def f(x, y):
        d = 1e9
        s = 1
        for i in range(n):
            ax, ay = pts[i]; bx, by = pts[i - 1]
            ex, ey = bx - ax, by - ay
            wx, wy = x - ax, y - ay
            t = max(0, min(1, (wx * ex + wy * ey) / (ex * ex + ey * ey)))
            dx, dy = wx - ex * t, wy - ey * t
            d = min(d, dx * dx + dy * dy)
            c1 = y >= ay; c2 = y < by; c3 = ex * wy > ey * wx
            if (c1 and c2 and c3) or (not c1 and not c2 and not c3):
                s = -s
        return s * math.sqrt(d) - round_r
    return f

def stroke(pts, w):
    """polyline of width w"""
    def f(x, y):
        d = 1e9
        for i in range(1, len(pts)):
            ax, ay = pts[i - 1]; bx, by = pts[i]
            ex, ey = bx - ax, by - ay
            t = max(0, min(1, ((x - ax) * ex + (y - ay) * ey) / (ex * ex + ey * ey)))
            d = min(d, math.hypot(x - ax - ex * t, y - ay - ey * t))
        return d - w / 2
    return f

def union(*fs):
    return lambda x, y: min(f(x, y) for f in fs)

def smooth_curve(pts, n=6):
    """Catmull-Rom through closed points: smoother silhouettes from few control points"""
    out = []
    m = len(pts)
    for i in range(m):
        p0, p1, p2, p3 = pts[i - 1], pts[i], pts[(i + 1) % m], pts[(i + 2) % m]
        for k in range(n):
            t = k / n
            t2, t3 = t * t, t * t * t
            out.append(tuple(0.5 * ((2 * p1[j]) + (-p0[j] + p2[j]) * t + (2 * p0[j] - 5 * p1[j] + 4 * p2[j] - p3[j]) * t2
                                    + (-p0[j] + 3 * p1[j] - 3 * p2[j] + p3[j]) * t3) for j in range(2)))
    return out

# ---------------- piece designs (layers back to front) ----------------
# A layer is (sdf, kind): kind 'body' gets the piece fill, 'line' is an outline-coloured stroke on top.
def base(x0=18, x1=82):
    return [(rbox(x0, 80, x1, 93, 5), 'body')]

def pawn():
    body = poly(smooth_curve([(25, 82), (36, 70), (42, 58), (58, 58), (64, 70), (75, 82)], 5))
    return base(22, 78) + [
        (body, 'body'),
        (rbox(31, 51, 69, 61, 5), 'body'),
        (circle(50, 37, 14), 'body'),
    ]

def rook():
    top = poly([(22, 44), (22, 13), (36, 13), (36, 22), (43, 22), (43, 13), (57, 13), (57, 22),
                (64, 22), (64, 13), (78, 13), (78, 44)], 2.0)
    return base() + [
        (rbox(24, 70, 76, 82, 4), 'body'),
        (poly([(31, 72), (34, 42), (66, 42), (69, 72)]), 'body'),
        (top, 'body'),
        (stroke([(30, 44), (70, 44)], 3.2), 'line'),
    ]

def knight():
    head = poly(smooth_curve([
        (74, 78), (77, 58), (74, 40), (67, 26), (60, 18), (57, 7), (50, 15), (40, 19),
        (29, 29), (20, 42), (15, 52), (19, 59), (28, 61), (38, 55), (44, 53), (41, 62),
        (33, 71), (30, 78)], 4))
    return base() + [
        (rbox(24, 70, 76, 82, 4), 'body'),
        (head, 'body'),
        (circle(42, 33, 3.4), 'line'),
        (circle(22, 52, 1.9), 'line'),
        (stroke([(63, 23), (70, 36), (72, 52), (70, 66)], 3.0), 'mane'),
    ]

def bishop():
    mitre = poly(smooth_curve([(50, 20), (63, 34), (68, 50), (63, 66), (37, 66), (32, 50), (37, 34)], 5))
    return base(20, 80) + [
        (poly([(27, 82), (36, 74), (64, 74), (73, 82)], 1), 'body'),
        (rbox(31, 64, 69, 75, 5), 'body'),
        (mitre, 'body'),
        (stroke([(48, 50), (61, 34)], 4.2), 'line'),
        (circle(50, 14, 6.5), 'body'),
    ]

def queen():
    crown = poly([(29, 75), (19, 33), (32, 50), (35, 27), (44, 47), (50, 23), (56, 47), (65, 27),
                  (68, 50), (81, 33), (71, 75)], 2.5)
    return base() + [
        (rbox(26, 70, 74, 82, 5), 'body'),
        (crown, 'body'),
        (circle(19, 27, 6), 'body'), (circle(35, 20, 6), 'body'), (circle(50, 16, 6.5), 'body'),
        (circle(65, 20, 6), 'body'), (circle(81, 27, 6), 'body'),
        (stroke([(31, 66), (69, 66)], 3.0), 'line'),
    ]

def king():
    cup = union(circle(33, 50, 16), circle(67, 50, 16), poly([(28, 76), (17, 52), (83, 52), (72, 76)]),
                rbox(42, 30, 58, 58, 7))
    return base() + [
        (rbox(24, 70, 76, 82, 5), 'body'),
        (cup, 'body'),
        (stroke([(50, 40), (50, 60)], 2.6), 'line'),
        (union(rbox(45.5, 4, 54.5, 30, 2), rbox(39, 11, 61, 19, 2)), 'body'),
    ]

PIECES = [pawn, knight, bishop, rook, queen, king]          # order matches P N B R Q K
NAMES = ['PAWN', 'KNIGHT', 'BISHOP', 'ROOK', 'QUEEN', 'KING']

# ---------------- rendering ----------------
OUTLINE_W = 4.2           # in 100-unit space
COL = {   # (fill top, fill bottom, outline, mane)
    'w': ((255, 255, 255), (222, 222, 218), (52, 52, 52), (180, 180, 176)),
    'b': ((104, 102, 100), (64, 62, 60), (30, 30, 30), (40, 40, 40)),
}

def lerp(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))

def sat(v):
    return 0.0 if v < 0 else 1.0 if v > 1 else v

def render(piece_fn, color, size):
    layers = piece_fn()
    ft, fb, oc, mc = COL[color]
    px = 100.0 / size
    aa = px * 0.75
    img = []
    for j in range(size):
        for i in range(size):
            x, y = (i + 0.5) * px, (j + 0.5) * px
            r = g = b = 0.0
            a = 0.0
            for f, kind in layers:
                d = f(x, y)
                if kind == 'body':
                    cov = sat(0.5 - d / aa)                      # outer edge (includes outline)
                    if cov <= 0: continue
                    inner = sat(0.5 - (d + OUTLINE_W) / aa)       # fill inside the outline
                    t = sat((y - 10) / 85)
                    fill = lerp(ft, fb, t * t)
                    # a soft highlight down the left, a shade down the right
                    lx = sat((x - 20) / 60)
                    fill = lerp(fill, (255, 255, 255), 0.10 * (1 - lx) * (1 if color == 'b' else 0.4))
                    fill = lerp(fill, (0, 0, 0), 0.10 * lx)
                    c = lerp(oc, fill, inner)
                elif kind == 'line':
                    cov = sat(0.5 - d / aa)
                    if cov <= 0: continue
                    c = oc
                else:   # mane: a subtle darker band
                    cov = sat(0.5 - d / aa) * 0.8
                    if cov <= 0: continue
                    c = mc
                r = r * (1 - cov) + c[0] * cov
                g = g * (1 - cov) + c[1] * cov
                b = b * (1 - cov) + c[2] * cov
                a = a * (1 - cov) + cov
            if a > 0:
                r, g, b = r / a if a < 1 else r, g / a if a < 1 else g, b / a if a < 1 else b
            img.append((int(min(255, r)), int(min(255, g)), int(min(255, b)), int(a * 255 + 0.5)))
    return img

def rgb565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)

def write_png(path, w, h, rgba):
    raw = b''.join(b'\x00' + bytes(sum((list(rgba[y * w + x]) for x in range(w)), [])) for y in range(h))
    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0))
    png += chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')
    open(path, 'wb').write(png)

def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    sizes = [('BIG', 56), ('SMALL', 28)]
    out = ['/* Generated by tools/gen_chess_pieces.py - do not edit. Chess piece sprites:',
           ' * RGB565 colour plus 8-bit alpha, white pieces then black, in P N B R Q K order. */',
           '#pragma once', '#include <stdint.h>', '']
    sprites = {}
    for tag, sz in sizes:
        out.append('#define CP_%s %d' % (tag, sz))
        for ci, color in enumerate('wb'):
            for pi, fn in enumerate(PIECES):
                img = render(fn, color, sz)
                sprites[(tag, color, pi)] = img
                name = 'cp_%s_%s_%d' % (tag.lower(), color, pi)
                out.append('static const uint16_t %s_c[%d] = {' % (name, sz * sz))
                for k in range(0, sz * sz, 16):
                    out.append('    ' + ', '.join('0x%04X' % rgb565(*p[:3]) for p in img[k:k + 16]) + ',')
                out.append('};')
                out.append('static const uint8_t %s_a[%d] = {' % (name, sz * sz))
                for k in range(0, sz * sz, 24):
                    out.append('    ' + ', '.join('%d' % p[3] for p in img[k:k + 24]) + ',')
                out.append('};')
        for kind, suf in (('uint16_t', 'c'), ('uint8_t', 'a')):
            out.append('static const %s *const CP_%s_%s[2][6] = {' % (kind, tag, suf.upper()))
            for color in 'wb':
                out.append('    { ' + ', '.join('cp_%s_%s_%d_%s' % (tag.lower(), color, pi, suf) for pi in range(6)) + ' },')
            out.append('};')
        out.append('')
    open(os.path.join(root, 'main', 'chess_pieces.h'), 'w', newline='\n').write('\n'.join(out) + '\n')

    if len(sys.argv) > 1:   # preview: the starting position on a green board
        S = 56
        W = H = 8 * S
        canvas = []
        for y in range(H):
            for x in range(W):
                light = ((x // S) + (y // S)) % 2 == 0
                canvas.append((235, 236, 208) if light else (119, 149, 86))
        back = [3, 1, 2, 4, 5, 2, 1, 3]
        layout = {}
        for f in range(8):
            layout[(f, 0)] = ('b', back[f]); layout[(f, 1)] = ('b', 0)
            layout[(f, 6)] = ('w', 0); layout[(f, 7)] = ('w', back[f])
        for (f, r), (c, p) in layout.items():
            img = sprites[('BIG', c, p)]
            for j in range(S):
                for i in range(S):
                    pr, pg, pb, pa = img[j * S + i]
                    k = (r * S + j) * W + f * S + i
                    br, bg, bb = canvas[k]
                    t = pa / 255
                    canvas[k] = (int(br + (pr - br) * t), int(bg + (pg - bg) * t), int(bb + (pb - bb) * t))
        write_png(sys.argv[1], W, H, [c + (255,) for c in canvas])

if __name__ == '__main__':
    main()
