#!/usr/bin/env python3
"""CC0 Japan models (Polygonal Mind, github.com/ToxSam/cc0-models-Polygonal-Mind) ko models.bin ke aakhir me jodta hai.
add_car.py ke baad ek baar chalao: python3 tools/add_japan.py <glb folder>"""
import os, struct, sys
import numpy as np, trimesh
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
path = os.path.join(ROOT, 'app/src/main/assets/models.bin'); data = open(path, 'rb').read()
count = struct.unpack('<I', data[:4])[0]; out = []
for name in ('Sakura01_Art', 'Japanese_Arch', 'Mountain01'):
    recs = []
    for g in trimesh.load(os.path.join(sys.argv[1], name + '.glb'), force='scene').dump():
        tri = g.vertices[g.faces]; n = np.repeat(g.face_normals[:, None], 3, 1)
        mat = g.visual.material; img = getattr(mat, 'baseColorTexture', None)
        if img is None:
            col = np.tile(np.array(mat.main_color[:4]), (len(g.faces), 3, 1)); alpha = col[..., 3]
        else:
            px = np.array(img.convert('RGBA')); uv = g.visual.uv[g.faces]
            # har face ke andar kai jagah se rang lo, paardarshi jagah chhod kar
            b = np.array([[a, c, 10 - a - c] for a in range(1, 9) for c in range(1, 10 - a)]) / 10
            s = np.einsum('kj,fjd->fkd', b, uv) % 1
            smp = px[((1 - s[..., 1]) * (px.shape[0] - 1)).astype(int), (s[..., 0] * (px.shape[1] - 1)).astype(int)].astype(float)
            w = (smp[..., 3] > 100)[..., None]; seen = w.mean(1)[:, 0]
            avg = (smp[..., :3] * w).sum(1) / np.maximum(w.sum(1), 1)
            col = np.repeat(avg[:, None], 3, 1); alpha = seen
            # patti wale card: jitna hissa bhara hai utna chhota trikon
            shrink = np.clip(np.sqrt(seen), 0.0, 1.0)[:, None, None]
            mid = tri.mean(1, keepdims=True); tri = mid + (tri - mid) * shrink
            print(name, 'faces', len(g.faces), 'bhara', seen.mean().round(2), 'rang', avg.mean(0).round())
        keep = alpha.reshape(len(g.faces), -1).mean(1) > 0.04
        rec = np.zeros(int(keep.sum()) * 3, dtype=[('p', '<f4', 3), ('c', 'u1', 4), ('n', 'i1', 4), ('t', '<u2', 2)])
        rec['p'] = tri[keep].reshape(-1, 3); rec['c'][:, :3] = col[keep][..., :3].reshape(-1, 3); rec['n'][:, :3] = n[keep].reshape(-1, 3) * 127
        rec['t'] = 4 * 65535 // 1024; recs.append(rec)
    rec = np.concatenate(recs); lo, hi = rec['p'].min(0), rec['p'].max(0)
    rec['p'] -= np.array([(lo[0] + hi[0]) / 2, lo[1], (lo[2] + hi[2]) / 2], dtype='f4')
    print(name, len(rec) // 3, 'tris', (hi - lo).round(2)); out.append(rec)
with open(path, 'wb') as f:
    f.write(struct.pack('<I', count + len(out)) + data[4:])
    for rec in out: f.write(struct.pack('<I', len(rec)) + rec.tobytes())
open(os.path.join(ROOT, 'app/src/main/cpp/japan_data.h'), 'w').write('// tools/add_japan.py ne banaya\n#pragma once\nconst int JAPAN_AT = %d;  // sakura, torii, pahaad\n' % count)
