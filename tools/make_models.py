#!/usr/bin/env python3
"""CC0 3D models ko game ki halki file (models.bin) me badalta hai.
Chalane ka tarika: python3 tools/make_models.py <packs-folder>
packs-folder: KayKit repos, km/ (Kenney mirror) aur guns/ (Quaternius zip)."""
import glob, io, json, os, struct, sys
import numpy as np
from PIL import Image

SRC = sys.argv[1]
OUT = os.path.join(os.path.dirname(__file__), '..', 'app', 'src', 'main', 'assets', 'models.bin')
LIGHT = np.array([0.35, 0.85, 0.4]); LIGHT /= np.linalg.norm(LIGHT)

def find(name):
    hits = sorted(glob.glob(os.path.join(SRC, '**', name), recursive=True))
    if not hits: sys.exit('model nahi mila: ' + name)
    return hits[0]

def load(path):
    data = open(path, 'rb').read()
    if path.endswith('.glb'):
        n = struct.unpack('<I', data[12:16])[0]
        j = json.loads(data[20:20 + n]); bins = [data[28 + n:]]
    else:
        j = json.loads(data)
        bins = [open(os.path.join(os.path.dirname(path), b['uri']), 'rb').read() for b in j['buffers']]
    return j, bins, os.path.dirname(path)

TYPES = {5120: 'i1', 5121: 'u1', 5122: '<i2', 5123: '<u2', 5125: '<u4', 5126: '<f4'}
SIZE = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}

def accessor(j, bins, i):
    a = j['accessors'][i]; v = j['bufferViews'][a['bufferView']]
    dt = np.dtype(TYPES[a['componentType']]); n = SIZE[a['type']]
    start = v.get('byteOffset', 0) + a.get('byteOffset', 0)
    stride = v.get('byteStride', dt.itemsize * n)
    raw = np.frombuffer(bins[v.get('buffer', 0)], np.uint8)
    rows = np.stack([raw[start + k * stride: start + k * stride + dt.itemsize * n] for k in range(a['count'])])
    out = np.frombuffer(rows.tobytes(), dt).reshape(a['count'], n)
    if a.get('normalized'): out = out / np.iinfo(dt).max
    return out

def texture(j, bins, folder, mat):
    m = j['materials'][mat].get('pbrMetallicRoughness', {})
    base = np.array(m.get('baseColorFactor', [1, 1, 1, 1])[:3])
    if 'baseColorTexture' not in m: return None, base
    img = j['images'][j['textures'][m['baseColorTexture']['index']]['source']]
    if 'uri' in img: pic = Image.open(os.path.join(folder, img['uri']))
    else:
        v = j['bufferViews'][img['bufferView']]; o = v.get('byteOffset', 0)
        pic = Image.open(io.BytesIO(bins[0][o:o + v['byteLength']]))
    return np.asarray(pic.convert('RGB'), float) / 255, base

def quat_matrix(q):
    x, y, z, w = q / np.linalg.norm(q)
    return np.array([[1 - 2 * (y*y + z*z), 2 * (x*y - z*w), 2 * (x*z + y*w)],
                     [2 * (x*y + z*w), 1 - 2 * (x*x + z*z), 2 * (y*z - x*w)],
                     [2 * (x*z - y*w), 2 * (y*z + x*w), 1 - 2 * (x*x + y*y)]])

def local(node, anim):
    if 'matrix' in node: return np.array(node['matrix']).reshape(4, 4).T
    t = anim.get('translation', node.get('translation', [0, 0, 0]))
    r = anim.get('rotation', node.get('rotation', [0, 0, 0, 1]))
    s = anim.get('scale', node.get('scale', [1, 1, 1]))
    m = np.eye(4); m[:3, :3] = quat_matrix(np.array(r, float)) @ np.diag(s); m[:3, 3] = t
    return m

def pose(j, bins, name, frac):
    """animation `name` ko `frac` (0..1) par rok kar har node ki value"""
    if not name: return {}
    a = next(x for x in j['animations'] if x['name'] == name)
    end = max(accessor(j, bins, s['input']).max() for s in a['samplers'])
    when = end * frac; out = {}
    for c in a['channels']:
        s = a['samplers'][c['sampler']]
        times = accessor(j, bins, s['input'])[:, 0]; vals = accessor(j, bins, s['output']).astype(float)
        if s.get('interpolation') == 'CUBICSPLINE': vals = vals[1::3]
        k = int(np.clip(np.searchsorted(times, when) - 1, 0, len(times) - 1)); k2 = min(k + 1, len(times) - 1)
        f = 0 if k2 == k or s.get('interpolation') == 'STEP' else float(np.clip((when - times[k]) / (times[k2] - times[k]), 0, 1))
        v0, v1 = vals[k], vals[k2]
        if c['target']['path'] == 'rotation' and np.dot(v0, v1) < 0: v1 = -v1
        out.setdefault(c['target']['node'], {})[c['target']['path']] = v0 * (1 - f) + v1 * f
    return out

def globals_of(j, anim):
    parent = {c: i for i, n in enumerate(j['nodes']) for c in n.get('children', [])}
    memo = {}
    def g(i):
        if i not in memo:
            m = local(j['nodes'][i], anim.get(i, {}))
            memo[i] = g(parent[i]) @ m if i in parent else m
        return memo[i]
    return g

def shade(tris, cols):
    n = np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0])
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    k = 0.62 + 0.38 * np.clip(n @ LIGHT, 0, 1)
    return tris, np.clip(cols * k[:, None, None], 0, 1)

def gltf_mesh(path, scale=1.0, anim=None, frac=0.0, only=None, upper=None):
    j, bins, folder = load(path); values = pose(j, bins, anim, frac)
    if upper:  # kamar se upar ka hissa doosre animation se (gun pakad ke chalna)
        for i, v in pose(j, bins, upper, 0.5).items():
            if j['nodes'][i].get('name') in UPPER_BONES: values[i] = v
    g = globals_of(j, values)
    tris, cols = [], []
    for i, node in enumerate(j['nodes']):
        if 'mesh' not in node or (only and not only(node)): continue
        for p in j['meshes'][node['mesh']]['primitives']:
            at = p['attributes']; pos = accessor(j, bins, at['POSITION']).astype(float)
            h = np.c_[pos, np.ones(len(pos))]
            if 'skin' in node:
                sk = j['skins'][node['skin']]
                ib = accessor(j, bins, sk['inverseBindMatrices']).reshape(-1, 4, 4).transpose(0, 2, 1)
                jm = np.stack([g(n) @ ib[k] for k, n in enumerate(sk['joints'])])
                ids = accessor(j, bins, at['JOINTS_0']).astype(int); w = accessor(j, bins, at['WEIGHTS_0']).astype(float)
                world = sum(w[:, k:k + 1] * np.einsum('nij,nj->ni', jm[ids[:, k]], h) for k in range(4))
            else:
                world = h @ g(i).T
            img, base = texture(j, bins, folder, p['material']) if 'material' in p else (None, np.ones(3))
            if img is None: col = np.tile(base ** (1 / 2.2), (len(pos), 1))
            else:
                uv = accessor(j, bins, at['TEXCOORD_0']).astype(float) % 1.0
                col = img[(uv[:, 1] * (img.shape[0] - 1)).astype(int), (uv[:, 0] * (img.shape[1] - 1)).astype(int)]
            idx = accessor(j, bins, p['indices'])[:, 0].astype(int).reshape(-1, 3)
            tris.append(world[:, :3][idx] * scale); cols.append(col[idx])
    return shade(np.concatenate(tris), np.concatenate(cols))

UPPER_BONES = {'spine', 'chest', 'head'} | {b + side for b in ['upperarm', 'lowerarm', 'wrist', 'hand', 'handslot'] for side in ['.l', '.r']}
is_legs = lambda n: 'skin' in n and 'Leg' in n['name']
is_torso = lambda n: ('skin' in n and 'Leg' not in n['name']) or any(k in n['name'] for k in ['Helmet', 'Hat', 'Cape'])

def gun_mesh(name, scale):
    path = find(name + '.obj'); mats, cur = {}, None
    for line in open(path[:-4] + '.mtl'):
        p = line.split()
        if p[:1] == ['newmtl']: cur = p[1]
        if p[:1] == ['Kd']: mats[cur] = np.array(p[1:4], float) ** (1 / 2.2)
    v, tris, cols, col = [], [], [], np.ones(3)
    for line in open(path):
        p = line.split()
        if not p: continue
        if p[0] == 'v': v.append([float(p[1]), float(p[2]), float(p[3])])
        elif p[0] == 'usemtl': col = mats[p[1]]
        elif p[0] == 'f':
            f = [int(x.split('/')[0]) - 1 for x in p[1:]]
            for k in range(1, len(f) - 1):
                tris.append([v[f[0]], v[f[k]], v[f[k + 1]]]); cols.append([col] * 3)
    t = np.array(tris)
    t = np.stack([-t[..., 2], t[..., 1], t[..., 0]], -1) * scale   # nali +z ki taraf
    return shade(t, np.array(cols))

# IDs ka order native.cpp ke enum Model se milna chahiye
models = [gltf_mesh(find(n + '.glb'), 1.5) for n in ['wall', 'wall-doorway-square', 'wall-window-square', 'floor', 'roof-flat-square']]
models += [gltf_mesh(find(n + '.gltf'), s) for n, s in [('bed_single_A', 1.0), ('chair_A', 1.1), ('table_medium', 0.9), ('cabinet_medium', 1.2), ('Box_A', 1.0)]]
models += [gun_mesh('Pistol_1', 0.45), gun_mesh('AssaultRifle_1', 0.42), gun_mesh('Shotgun_1', 0.3), gltf_mesh(find('Box_B.gltf'), 1.2)]
# ped, patthar, jhaadi (ids ka order world.h ke PropType jaisa)
for n, s in [('tree_default', 3.4), ('tree_oak', 4.2), ('tree_pineRoundA', 4.4), ('rock_largeA', 3.6), ('rock_tallA', 3.0),
             ('plant_bush', 4.0), ('grass_large', 2.6), ('flower_redA', 2.2), ('log_large', 2.6), ('tent_detailedOpen', 4.5), ('campfire_stones', 2.4)]:
    models.append(gltf_mesh(find(n + '.glb'), s))
# har character: 20 pair ke frame (aakhri = baithna) (khada, aage 6, peeche 4, bayein 4, daayein 4) + 2 dhad (pistol, lambi gun)
HEROES = ['Rogue_Hooded', 'Knight', 'Barbarian', 'Mage', 'Rogue']   # MainActivity ke naamon ka yahi order
MOVES = [('Idle', 1), ('Running_A', 6), ('Walking_Backwards', 4), ('Running_Strafe_Left', 4), ('Running_Strafe_Right', 4)]
HOLDS = ['1H_Ranged_Aiming', '2H_Ranged_Aiming']
S = 0.95
frames = [(name, k / n) for name, n in MOVES for k in range(n)] + [('Sit_Chair_Idle', 0.0)]
for who in HEROES:
    path = find(who + '.glb')
    for name, frac in frames:
        models.append(gltf_mesh(path, S, name, frac, only=is_legs))
    for hold in HOLDS:
        models.append(gltf_mesh(path, S, 'Idle', 0, only=is_torso, upper=hold))

# dhad kamar ke saath hile, aur gun haath me rahe: ye numbers header me
j, bins, _ = load(find('Knight.glb'))
node = {n.get('name'): i for i, n in enumerate(j['nodes'])}
def where(bone, anim, frac, upper=None):
    values = pose(j, bins, anim, frac)
    if upper:
        for i, v in pose(j, bins, upper, 0.5).items():
            if j['nodes'][i].get('name') in UPPER_BONES: values[i] = v
    return globals_of(j, values)(node[bone])[:3, 3] * S
base = where('hips', 'Idle', 0)
vec = lambda v: '{%.3ff, %.3ff, %.3ff}' % tuple(v)
with open(os.path.join(os.path.dirname(OUT), '..', 'cpp', 'anim_data.h'), 'w') as f:
    f.write('// tools/make_models.py ne banaya; haath se mat badlo\n#pragma once\n')
    f.write('const int STATIC_MODELS = 25, LEG_FRAMES = %d, HERO_MODELS = %d, HEROES = %d;\n' % (len(frames), len(frames) + 2, len(HEROES)))
    f.write('const float HIP_SHIFT[%d][3] = {%s};\n' % (len(frames), ', '.join(vec(where('hips', n, k) - base) for n, k in frames)))
    f.write('const float HAND[2][3] = {%s};\n' % ', '.join(vec(where('handslot.r', 'Idle', 0, h)) for h in HOLDS))

with open(OUT, 'wb') as f:
    f.write(struct.pack('<I', len(models)))
    for tris, cols in models:
        pos = tris.reshape(-1, 3).astype('<f4'); rgb = (cols.reshape(-1, 3) * 255).astype(np.uint8)
        rec = np.zeros(len(pos), dtype=[('p', '<f4', 3), ('c', 'u1', 4)])
        rec['p'] = pos; rec['c'][:, :3] = rgb; rec['c'][:, 3] = 255
        f.write(struct.pack('<I', len(pos))); f.write(rec.tobytes())
print(len(models), 'models,', os.path.getsize(OUT) // 1024, 'KB')
for tris, _ in models[:0]:
    a = tris.reshape(-1, 3); print(np.round(a.min(0), 1), np.round(a.max(0), 1))
