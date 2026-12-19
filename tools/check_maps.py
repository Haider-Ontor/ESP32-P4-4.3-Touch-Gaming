"""Offline check of Iron Bastion map geometry (mirrors td.c path / tent / spot placement).
Usage: python tools/check_maps.py   - prints spots per level, fails on bad layouts."""
import math, re, sys, os
SRC = os.path.join(os.path.dirname(__file__), '..', 'main', 'td_data.h')
txt = open(SRC).read()
maps = [(m.group(1), int(m.group(2)), [tuple(map(int, p)) for p in re.findall(r'\{(-?\d+),(-?\d+)\}', m.group(3))])
        for m in re.finditer(r'\{ "([A-Z ]+)",\s*(\d+), \{(.*?)\}, BIOME', txt)]
W, H = 400, 240
REG = [(0, 12, [0]), (12, 16, [4, 6, 7, 8]), (28, 17, [9, 10, 11]), (45, 17, [12, 14, 13])]

def level_map(l):
    if l < 12: return l % 6, 0
    for first, count, ms in reversed(REG):
        if l >= first:
            i = l - first
            return ms[i % len(ms)], (i // len(ms)) & 1

def setup(pts):
    seg = [math.dist(pts[i], pts[i + 1]) for i in range(len(pts) - 1)]
    return seg, sum(seg)

def path_at(pts, seg, s):
    for i in range(len(pts) - 1):
        if s <= seg[i] or i == len(pts) - 2:
            t = s / seg[i] if seg[i] > 0 else 0
            dx, dy = pts[i + 1][0] - pts[i][0], pts[i + 1][1] - pts[i][1]
            return pts[i][0] + dx * t, pts[i][1] + dy * t, -dy / seg[i], dx / seg[i]
        s -= seg[i]

def path_dist(pts, x, y):
    best = 1e18
    for i in range(len(pts) - 1):
        ax, ay = pts[i]; bx, by = pts[i + 1]; dx, dy = bx - ax, by - ay
        t = max(0, min(1, ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy)))
        best = min(best, (ax + dx * t - x) ** 2 + (ay + dy * t - y) ** 2)
    return math.sqrt(best)

def exit_s(pts, seg, plen):
    s = plen
    while s > 0:
        x, y, _, _ = path_at(pts, seg, s)
        if 10 <= x < W - 10 and 22 <= y < H - 10: break
        s -= 2
    return s

def place_tent(pts, seg, plen):
    best, tent = -1, (W // 2, H // 2)
    es = exit_s(pts, seg, plen)
    back = 22
    while back <= 70:
        x, y, nx, ny = path_at(pts, seg, max(0, es - back))
        for side in (-1, 1):
            cx, cy = x + nx * side * 24, y + ny * side * 24
            if cx < 18 or cx > W - 18 or cy < 44 or cy > H - 12: continue
            if cx < 104 and cy > H - 36: continue
            if cx > W - 60 and cy < 34: continue
            d = path_dist(pts, cx, cy)
            if d < 18: continue
            if d - back * 0.3 > best: best, tent = d - back * 0.3, (int(cx), int(cy))
        back += 8
    return tent

def find_spots(pts, seg, plen, tent):
    spots = []
    s = 18
    while s < plen and len(spots) < 18:
        x, y, nx, ny = path_at(pts, seg, s)
        for side in (-1, 1):
            cx, cy = x + nx * side * 28, y + ny * side * 28
            if cx < 16 or cx > W - 16 or cy < 30 or cy > H - 14: continue
            if path_dist(pts, cx, cy) < 24: continue
            ok = all((sx - cx) ** 2 + (sy - cy) ** 2 >= 44 * 44 for sx, sy in spots)
            if cx < 80 and cy > H - 34: ok = False
            if abs(cx - tent[0]) < 30 and abs(cy - tent[1]) < 30: ok = False
            if not ok or len(spots) >= 18: continue
            spots.append((int(cx), int(cy)))
        s += 5
    return spots

def crosses(pts):
    def inter(p1, p2, p3, p4):
        def o(a, b, c): return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        d1, d2, d3, d4 = o(p3, p4, p1), o(p3, p4, p2), o(p1, p2, p3), o(p1, p2, p4)
        return d1 * d2 < 0 and d3 * d4 < 0
    return any(inter(pts[i], pts[i + 1], pts[j], pts[j + 1]) for i in range(len(pts) - 1) for j in range(i + 2, len(pts) - 1))

bad = 0
for m in maps:
    if len(m[2]) != m[1]: print('POINT COUNT MISMATCH', m[0]); bad += 1
    if crosses(m[2]): print('PATH CROSSES ITSELF', m[0]); bad += 1
for l in range(62):
    mi, mirror = level_map(l)
    name, n, pts = maps[mi]
    if mirror: pts = [(W - x, y) for x, y in pts]
    seg, plen = setup(pts)
    tent = place_tent(pts, seg, plen)
    spots = find_spots(pts, seg, plen, tent)
    flag = '' if len(spots) >= 8 and path_dist(pts, *tent) >= 16 else '  <-- BAD'
    bad += bool(flag)
    print(f'L{l + 1:<2} {name:<15} {"mirror" if mirror else "      "} path {plen:4.0f}  spots {len(spots):2d}  tent {tent}{flag}')
print('maps', len(maps), 'bad', bad)
sys.exit(1 if bad else 0)
