import sys
from PIL import Image
rows = open(sys.argv[1]).read().split()
img = Image.new('RGB', (400, len(rows)))
px = img.load()
for y, r in enumerate(rows):
    for x in range(400):
        p = int(r[x*4:x*4+4], 16)
        px[x, y] = (((p >> 11) & 31) * 255 // 31, ((p >> 5) & 63) * 255 // 63, (p & 31) * 255 // 31)
img.resize((800, len(rows) * 2), Image.NEAREST).save(sys.argv[2])
