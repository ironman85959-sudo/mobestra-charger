#!/usr/bin/env python3
"""Quaternius gun pack (CC0) se SMG, sniper, chaaku aur scope: app/src/main/assets/guns.bin
Chalane ka tarika: python3 tools/make_guns.py <pack ka OBJ folder>"""
import os, struct, sys
import numpy as np

SRC = sys.argv[1]
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'app/src/main/assets/guns.bin')

def mesh(name, length):
    colors = {}
    for line in open(os.path.join(SRC, name + '.mtl')):
        p = line.split()
        if p and p[0] == 'newmtl': key = p[1]
        elif p and p[0] == 'Kd': colors[key] = np.array(p[1:4], float) ** (1 / 2.2)  # linear se screen ka rang
    v, tris, cols, col = [], [], [], np.ones(3) * 0.3
    for line in open(os.path.join(SRC, name + '.obj')):
        p = line.split()
        if not p: continue
        if p[0] == 'v': v.append([float(x) for x in p[1:4]])
        elif p[0] == 'usemtl': col = colors.get(p[1], col)
        elif p[0] == 'f':
            f = [int(x.split('/')[0]) - 1 for x in p[1:]]
            for k in range(1, len(f) - 1): tris.append([v[f[0]], v[f[k]], v[f[k + 1]]]); cols.append([col] * 3)
    t = np.array(tris)
    t = np.stack([-t[..., 2], t[..., 1], t[..., 0]], -1)  # pack me nali +x, game me +z
    t *= length / np.ptp(t[..., 2])
    n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]); n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    rec = np.zeros(len(t) * 3, dtype=[('p', '<f4', 3), ('c', 'u1', 4), ('n', 'i1', 4), ('t', '<u2', 2)])
    rec['p'] = t.reshape(-1, 3)
    rec['c'][:, :3] = (np.clip(np.array(cols), 0, 1) * 255).reshape(-1, 3)
    rec['n'][:, :3] = np.repeat((n * 127)[:, None], 3, 1).reshape(-1, 3)
    rec['t'] = int(4 / 1024 * 65535)  # atlas ka safed hissa
    print(name, len(t), 'tris')
    return rec

# order native.cpp ke gunModel() jaisa: SMG, sniper, chaaku, phir scope 3 tarah ke
models = [mesh('SubmachineGun_1', 0.62), mesh('SniperRifle_2', 1.2), mesh('Accessories/Bayonet', 0.4),
          mesh('Accessories/Scope_1', 0.2), mesh('Accessories/Scope_2', 0.3), mesh('Accessories/Scope_3', 0.36)]
with open(OUT, 'wb') as f:
    f.write(struct.pack('<I', len(models)))
    for m in models: f.write(struct.pack('<I', len(m)) + m.tobytes())
print(os.path.getsize(OUT), 'bytes')
