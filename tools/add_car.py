#!/usr/bin/env python3
"""Khronos CarConcept.glb (CC BY 4.0) ko models.bin ke aakhir me jodta hai. make_models.py ke baad chalao.
python3 tools/add_car.py CarConcept.glb"""
import io, json, os, struct, sys
import numpy as np, fast_simplification
from scipy.spatial import cKDTree
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
exec(open(os.path.join(ROOT, 'tools/make_models.py')).read().split("# ---------- glTF ----------")[1].split("# ---------- ped, ghaas")[0],
     g := {'json': json, 'struct': struct, 'np': np, 'os': os, 'TYPES': {5120: 'i1', 5121: 'u1', 5122: '<i2', 5123: '<u2', 5125: '<u4', 5126: '<f4'}, 'SIZE': {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}})
j, bins = g['load'](sys.argv[1]); acc = g['acc']

def local(n):
    if 'matrix' in n: return np.array(n['matrix'], float).reshape(4, 4).T
    x, y, z, w = n.get('rotation', [0, 0, 0, 1]); m = np.eye(4)
    m[:3, :3] = np.array([[1-2*(y*y+z*z), 2*(x*y-z*w), 2*(x*z+y*w)], [2*(x*y+z*w), 1-2*(x*x+z*z), 2*(y*z-x*w)], [2*(x*z-y*w), 2*(y*z+x*w), 1-2*(x*x+y*y)]]) @ np.diag(n.get('scale', [1, 1, 1]))
    m[:3, 3] = n.get('translation', [0, 0, 0]); return m

def colour(name):
    for key, c in [('Paint 1', (1, 1, 1)), ('Paint 2', (.09, .09, .1)), ('Glass', (.05, .09, .13)), ('Carmine', (.5, .05, .04)), ('Headlight', (.95, .98, 1)),
                   ('Brakelight', (.8, .04, .05)), ('Signal', (1, .55, .05)), ('Mirror', (.75, .78, .82)), ('Rim2', (.78, .8, .85)), ('Disc', (.45, .46, .48)),
                   ('Brake', (.75, .05, .03)), ('Tire', (.05, .05, .055)), ('Hardware', (.3, .3, .32)), ('License', (.8, .8, .8))]:
        if key in name: return c
    return (.07, .07, .08)

groups = {'paint': [], 'rest': [], 'glass': [], 'wheel': []}
def walk(i, parent, wheel):
    n = j['nodes'][i]; m = parent @ local(n); name = n.get('name', '')
    wheel = wheel or (name if name.startswith('Wheel') else '')
    if 'mesh' in n:
        for p in j['meshes'][n['mesh']]['primitives']:
            mat = j['materials'][p['material']].get('name', '')
            pos = acc(j, bins, p['attributes']['POSITION']).astype(float) @ m[:3, :3].T + m[:3, 3]
            nor = acc(j, bins, p['attributes']['NORMAL']).astype(float) @ np.linalg.inv(m[:3, :3])
            tri = pos[acc(j, bins, p['indices'])[:, 0].astype(int).reshape(-1, 3)]
            key = 'wheel' if wheel else 'glass' if 'Glass' in mat else 'paint' if 'Paint 1' in mat else 'rest'
            if not wheel or wheel.startswith('WheelFrontL'): groups[key].append((tri, pos, nor, colour(mat)))
    for c in n.get('children', []): walk(c, m, wheel)
for r in j['scenes'][0]['nodes']: walk(r, np.eye(4), '')

allpos = np.concatenate([p for k in ('paint', 'rest') for _, p, _, _ in groups[k]])
lo, hi = allpos.min(0), allpos.max(0)
wheel = np.concatenate([p for _, p, _, _ in groups['wheel']]); wc = (wheel.min(0) + wheel.max(0)) / 2
flip = 1 if wc[2] > (lo[2] + hi[2]) / 2 else -1  # aage = +z
k = 4.5 / (hi[2] - lo[2]); R = np.diag([flip, 1, flip])
base = np.array([(lo[0] + hi[0]) / 2, wheel[:, 1].min(), (lo[2] + hi[2]) / 2])

out, budget = [], {'paint': 20000, 'rest': 20000, 'glass': 2500, 'wheel': 6000}
for key, parts in groups.items():
    total = sum(len(t) for t, *_ in parts); recs = []
    for tri, pos, nor, col in parts:
        uniq, inv = np.unique(np.round(tri.reshape(-1, 3), 4), axis=0, return_inverse=True)
        v, f = uniq.astype(np.float32), inv.reshape(-1, 3)
        want = max(12, int(budget[key] * len(tri) / total))
        if len(f) > want: v, f = fast_simplification.simplify(v, f, 1 - want / len(f))
        near = cKDTree(pos).query(v)[1]
        n = nor[near] @ R; n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
        w = (v - (wc if key == 'wheel' else base)) @ R * k
        rec = np.zeros(len(f) * 3, dtype=[('p', '<f4', 3), ('c', 'u1', 4), ('n', 'i1', 4), ('t', '<u2', 2)])
        rec['p'] = w[f].reshape(-1, 3); rec['c'][:, :3] = np.array(col) * 255; rec['n'][:, :3] = (n[f].reshape(-1, 3) * 127)
        rec['t'] = 4 * 65535 // 1024
        recs.append(rec)
    out.append(np.concatenate(recs)); print(key, len(out[-1]) // 3, 'tris')
c = (wc - base) @ R * k
path = os.path.join(ROOT, 'app/src/main/assets/models.bin'); data = open(path, 'rb').read(); count = struct.unpack('<I', data[:4])[0]
with open(path, 'wb') as f:
    f.write(struct.pack('<I', count + 4) + data[4:])
    for rec in out: f.write(struct.pack('<I', len(rec)) + rec.tobytes())
open(os.path.join(ROOT, 'app/src/main/cpp/car_data.h'), 'w').write(
    '// tools/add_car.py ne banaya\n#pragma once\nconst int CONCEPT_AT = %d;\nconst float CONCEPT_X = %.3ff, CONCEPT_Y = %.3ff, CONCEPT_Z = %.3ff;\n' % (count, abs(c[0]), c[1], abs(c[2])))
