#!/usr/bin/env python3
"""Japanese town map (CC BY 4.0, Michal Solarek) -> models.bin + assets/town.webp.
add_japan.py ke baad ek baar: python3 tools/add_town.py <scene.gltf>"""
import os, struct, sys
import numpy as np, trimesh
from PIL import Image
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
path = os.path.join(ROOT, 'app/src/main/assets/models.bin'); data = open(path, 'rb').read()
count = struct.unpack('<I', data[:4])[0]
atlas = Image.new('RGBA', (4096, 4096), (128, 128, 128, 255)); recs = []
for i, g in enumerate(trimesh.load(sys.argv[1], force='scene').dump()):
    cx, cy = i % 4, i // 4
    atlas.paste(g.visual.material.baseColorTexture.convert('RGB').resize((1024, 1024)), (cx * 1024, cy * 1024))
    uv = np.clip(g.visual.uv[g.faces], 0.002, 0.998)
    rec = np.zeros(len(g.faces) * 3, dtype=[('p', '<f4', 3), ('c', 'u1', 4), ('n', 'i1', 4), ('t', '<u2', 2)])
    p = g.vertices[g.faces].reshape(-1, 3) * 0.048
    rec['p'] = np.stack([p[:, 2], p[:, 1], -p[:, 0]], 1)  # 90 degree ghumao: lambai x par
    n = g.vertex_normals[g.faces].reshape(-1, 3)
    rec['n'][:, :3] = np.stack([n[:, 2], n[:, 1], -n[:, 0]], 1) * 127
    rec['c'][:] = 255
    rec['t'] = (np.stack([(cx + uv[..., 0]) / 4, (cy + 1 - uv[..., 1]) / 4], -1).reshape(-1, 2)) * 65535
    recs.append(rec)
rec = np.concatenate(recs)
atlas.save(os.path.join(ROOT, 'app/src/main/assets/town.webp'), quality=85)
with open(path, 'wb') as f:
    f.write(struct.pack('<I', count + 1) + data[4:] + struct.pack('<I', len(rec)) + rec.tobytes())
open(os.path.join(ROOT, 'app/src/main/cpp/town_data.h'), 'w').write('// tools/add_town.py ne banaya\n#pragma once\nconst int TOWN_AT = %d;\n' % count)
print(len(rec) // 3, 'tris')
