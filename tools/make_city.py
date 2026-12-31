#!/usr/bin/env python3
"""User ki di hui photo-sheet se shehar ka atlas: app/src/main/assets/city.webp aur cpp/city_atlas.h
chalane ka tareeka: python3 -I tools/make_city.py sheetA.png sheetB.png"""
import sys
from PIL import Image, ImageDraw, ImageFilter

A, B = (Image.open(p).convert('RGB') for p in sys.argv[1:3])
# naam: (sheet, x0, y0, x1, y1, bada karo, aasmaan hatao)
CUTS = {
    'MODERN': (B, 18, 14, 476, 436, 1.5, True), 'OLD': (B, 497, 22, 880, 436, 1.5, False),
    'APART': (B, 899, 11, 1199, 436, 1.5, False), 'SHOP': (B, 15, 452, 309, 683, 1.6, False),
    'VILLAGE': (B, 318, 462, 682, 681, 1.5, True), 'PINK': (B, 695, 449, 999, 689, 1.6, True),
    'WALL': (B, 1015, 463, 1281, 685, 1.3, True), 'BUILD': (A, 1303, 42, 1534, 332, 1.6, True),
    'TEMPLE': (A, 1128, 10, 1345, 345, 1.6, True), 'BRICK': (B, 1224, 12, 1379, 430, 1.0, False),
    'PLASTER': (A, 16, 810, 142, 926, 2.0, False), 'CONCRETE': (A, 358, 810, 458, 926, 2.0, False),
    'ROOF': (A, 724, 810, 828, 924, 2.0, False), 'AWNING': (B, 12, 514, 274, 553, 1.5, False),
    'AC': (B, 1126, 710, 1209, 779, 2.0, False), 'CRATE': (B, 352, 872, 420, 990, 1.6, False),
    'BARREL': (B, 508, 860, 597, 995, 1.6, False), 'BIN': (B, 640, 872, 710, 990, 1.6, False),
    'POST': (B, 1010, 880, 1064, 990, 1.6, False), 'BARRIER': (B, 1106, 901, 1270, 985, 1.5, False),
    'BOARD': (B, 70, 455, 252, 500, 2.0, False), 'TANK': (B, 1448, 22, 1528, 100, 2.0, False),
    'PIPE': (B, 1403, 40, 1427, 420, 1.0, False),
    # kamron ka saamaan
    'TV': (A, 141, 436, 185, 463, 3.0, False), 'POSTER1': (A, 373, 412, 395, 448, 3.0, False),
    'POSTER2': (A, 399, 412, 421, 448, 3.0, False), 'POSTER3': (A, 964, 411, 987, 443, 3.0, False),
    'POSTER4': (A, 1119, 415, 1150, 448, 3.0, False), 'KITCHEN': (A, 576, 462, 676, 508, 3.0, False),
    'CABINET': (A, 590, 405, 676, 438, 3.0, False), 'FRIDGE': (A, 680, 424, 704, 504, 2.5, False),
    'WOOD': (A, 1094, 810, 1172, 924, 2.0, False), 'TILE': (A, 966, 810, 1036, 924, 2.0, False),
}

def nosky(im):
    """kinaaron se juda neela/gehra aasmaan paardarshi"""
    w, h = im.size
    px = im.load()
    def sky(x, y):
        r, g, b = px[x, y]
        return (b > 90 and b > r + 28 and b >= g) or (b > r + 12 and r + g + b < 150 and y < h * 0.45)
    seen = bytearray(w * h)
    todo = [(x, 0) for x in range(w)] + [(0, y) for y in range(int(h * 0.8))] + [(w - 1, y) for y in range(int(h * 0.8))]
    while todo:
        x, y = todo.pop()
        if 0 <= x < w and 0 <= y < h and not seen[y * w + x] and sky(x, y):
            seen[y * w + x] = 1
            todo += [(x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)]
    return Image.frombytes('L', (w, h), bytes(0 if s else 255 for s in seen))

SIZE, PAD = 2048, 6
tiles = []
for name, (sheet, x0, y0, x1, y1, scale, key) in CUTS.items():
    cut = sheet.crop((x0, y0, x1, y1))
    alpha = nosky(cut) if key else Image.new('L', cut.size, 255)
    size = (round(cut.width * scale), round(cut.height * scale))
    big = cut.resize(size, Image.LANCZOS).filter(ImageFilter.UnsharpMask(1.2, 25, 3))
    big.putalpha(alpha.resize(size, Image.BILINEAR))
    tiles.append((name, big))
tiles.sort(key=lambda t: -t[1].height)
atlas = Image.new('RGBA', (SIZE, SIZE), (128, 128, 128, 255))
x = y = row = 0
rects = {}
for name, im in tiles:
    w, h = im.width + PAD * 2, im.height + PAD * 2
    if x + w > SIZE:
        x, y, row = 0, y + row, 0
    assert y + h <= SIZE, 'atlas bhar gaya: ' + name
    # kinaare bahar tak kheencho taaki mipmap me padosi ka rang na aaye
    atlas.paste(im.resize((w, h)), (x, y))
    for dx in range(-PAD, PAD + 1, PAD):
        for dy in range(-PAD, PAD + 1, PAD):
            atlas.paste(im, (x + PAD + dx, y + PAD + dy))
    atlas.paste(im, (x + PAD, y + PAD))
    rects[name] = (x + PAD, y + PAD, im.width, im.height)
    x, row = x + w, max(row, h)
atlas.save('app/src/main/assets/city.webp', quality=90, method=6, exact=True)
with open('app/src/main/cpp/city_atlas.h', 'w') as f:
    f.write('// tools/make_city.py ne banaya; haath se mat badlo\n#pragma once\nnamespace gfx {\nstruct Cut { float u0, v0, u1, v1, aspect; };\n')
    for name in CUTS:
        cx, cy, w, h = rects[name]
        f.write('const Cut CUT_%s = {%.6ff, %.6ff, %.6ff, %.6ff, %.4ff};\n' % (name, (cx + 0.5) / SIZE, (cy + 0.5) / SIZE, (cx + w - 0.5) / SIZE, (cy + h - 0.5) / SIZE, w / h))
    f.write('}\n')
print('atlas tak bhara', y + row)
