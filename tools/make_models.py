#!/usr/bin/env python3
"""CC0 models ko models.bin + atlas.png + sky.jpg + anim_data.h me badalta hai.
Chalane ka tarika: python3 tools/make_models.py <assets-folder>   (CREDITS.md me folder ka dhancha)
Vertex (24 byte): pos f32x3 | rgba u8x4 (a = character ka palette number) | normal i8x4 | uv u16x2"""
import glob, io, json, os, struct, sys
import numpy as np, cv2, fast_simplification
from PIL import Image

SRC = sys.argv[1]
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
ASSETS = os.path.join(ROOT, 'app/src/main/assets')
NATURE = os.path.join(SRC, 'tilakverse-assets/quaternius/stylized-nature-megakit/glTF')
FURN = os.path.join(SRC, 'tilakverse-assets/quaternius/furniture-pack')
CHARS = os.path.join(SRC, 'moorfall-assets')
SKY = os.path.join(SRC, 'sky.hdr')
TYPES = {5120: 'i1', 5121: 'u1', 5122: '<i2', 5123: '<u2', 5125: '<u4', 5126: '<f4'}
SIZE = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}
WHITE = np.array([4 / 1024, 4 / 1024])

# ---------- atlas: 256 px ke khane; khana 0 safed (bina texture wali cheezein) ----------
TEX = ['', 'Leaves_NormalTree_C', 'Leaf_Pine_C', 'Grass', 'Leaves_TwistedTree_C', 'Flowers', 'Leaves', 'Rocks_Diffuse', 'Bark_NormalTree']
atlas = Image.new('RGBA', (1024, 1024), (255, 255, 255, 255))
for i, n in enumerate(TEX[1:], 1):
    im = Image.open(os.path.join(NATURE, n + '.png')).convert('RGBA').resize((256, 256), Image.LANCZOS)
    atlas.paste(im, (i % 4 * 256, i // 4 * 256))
atlas.save(os.path.join(ASSETS, 'atlas.png'), optimize=True)

def cell(name, uv):  # 0..1 uv ko atlas ke khane me
    i = TEX.index(name)
    return (np.clip(uv, 0.004, 0.996) + [i % 4, i // 4]) / 4

def mesh(tris, rgb, uv=None, idx=0, normals=None):
    tris = np.asarray(tris, float)
    n = len(tris)
    if normals is None:
        f = np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0])
        f /= np.maximum(np.linalg.norm(f, axis=1, keepdims=True), 1e-9)
        normals = np.repeat(f[:, None], 3, 1)
    rec = np.zeros(n * 3, dtype=[('p', '<f4', 3), ('c', 'u1', 4), ('n', 'i1', 4), ('t', '<u2', 2)])
    rec['p'] = tris.reshape(-1, 3)
    rec['c'][:, :3] = (np.clip(np.broadcast_to(rgb, (n, 3, 3)), 0, 1) * 255).reshape(-1, 3)
    rec['c'][:, 3] = np.broadcast_to(idx, (n, 3)).reshape(-1)
    rec['n'][:, :3] = (np.clip(normals, -1, 1) * 127).reshape(-1, 3)
    rec['t'] = (np.broadcast_to(WHITE if uv is None else uv, (n, 3, 2)) * 65535).reshape(-1, 2)
    return rec

# ---------- purane saade models (ghar ke tukde, bandook, tambu...) ----------
def base_models():
    v = open(os.path.join(ROOT, 'tools/base_models.bin'), 'rb').read(); o = 4; out = []
    for _ in range(struct.unpack('<I', v[:4])[0]):
        c = struct.unpack('<I', v[o:o + 4])[0]; o += 4
        a = np.frombuffer(v, dtype=[('p', '<f4', 3), ('c', 'u1', 4)], count=c, offset=o); o += c * 16
        t = a['p'].reshape(-1, 3, 3).astype(float); col = a['c'][:, :3].reshape(-1, 3, 3) / 255
        # purani file me roshni rang me pakki thi; use hatao, ab shader roshni deta hai
        f = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]); f /= np.maximum(np.linalg.norm(f, axis=1, keepdims=True), 1e-9)
        light = np.array([0.35, 0.85, 0.4]); light /= np.linalg.norm(light)
        k = 0.62 + 0.38 * np.clip(f @ light, 0, 1)
        out.append((t, np.clip(col / k[:, None, None], 0, 1)))
    return out

def fit(t, length=None, height=None, axis=2):  # naap metre me
    k = length / np.ptp(t[..., axis]) if length else height / np.ptp(t[..., 1])
    return t * k

# ---------- furniture OBJ ----------
def paint(model, material):
    """is pack ke .mtl me sab rang slate hain, isliye material ke naam se rang"""
    m = material.split('.')[0].lower()
    if m == 'sheets': return np.array([0.30, 0.45, 0.62])
    if m.startswith('sofa'): return np.array([0.36, 0.45, 0.34])
    if m == 'white': return np.array([0.86, 0.84, 0.78])
    if 'dark' in m or 'black' in m: return np.array([0.30, 0.19, 0.11])
    if 'wood' in m or 'brown' in m: return np.array([0.58, 0.40, 0.23])
    if 'green' in m or 'leaf' in m or 'plant' in m: return np.array([0.27, 0.48, 0.20])
    if 'light' in m or 'lamp' in m or 'yellow' in m: return np.array([0.95, 0.85, 0.55])
    if 'red' in m: return np.array([0.62, 0.22, 0.18])
    if 'blue' in m: return np.array([0.25, 0.38, 0.62])
    if model.startswith('BookCase'): return np.array([[0.62, 0.22, 0.18], [0.25, 0.38, 0.55], [0.75, 0.65, 0.35]][sum(map(ord, material)) % 3])
    return np.array([0.55, 0.50, 0.44])

def obj(name, height, turn=0):
    v, tris, cols, col = [], [], [], np.ones(3)
    for line in open(os.path.join(FURN, 'OBJ', name + '.obj')):
        p = line.split()
        if not p: continue
        if p[0] == 'v': v.append([float(x) for x in p[1:4]])
        elif p[0] == 'usemtl': col = paint(name, p[1])
        elif p[0] == 'f':
            f = [int(x.split('/')[0]) - 1 for x in p[1:]]
            for k in range(1, len(f) - 1): tris.append([v[f[0]], v[f[k]], v[f[k + 1]]]); cols.append([col] * 3)
    t = np.array(tris)
    lo, hi = t.reshape(-1, 3).min(0), t.reshape(-1, 3).max(0)
    t = (t - [(lo[0] + hi[0]) / 2, lo[1], (lo[2] + hi[2]) / 2]) * (height / (hi[1] - lo[1]))
    print('  %-16s %.2f x %.2f x %.2f m' % ((name,) + tuple(np.ptp(t.reshape(-1, 3), axis=0))))
    return mesh(t, np.array(cols))

# ---------- glTF ----------
def load(path):
    data = open(path, 'rb').read()
    if path.endswith('.glb'):
        n = struct.unpack('<I', data[12:16])[0]
        j = json.loads(data[20:20 + n]); bins = [data[28 + n:]]
    else:
        j = json.loads(data)
        bins = [open(os.path.join(os.path.dirname(path), b['uri']), 'rb').read() for b in j['buffers']]
    return j, bins

def acc(j, bins, i):
    a = j['accessors'][i]; v = j['bufferViews'][a['bufferView']]
    dt = np.dtype(TYPES[a['componentType']]); n = SIZE[a['type']]
    start = v.get('byteOffset', 0) + a.get('byteOffset', 0)
    stride = v.get('byteStride', dt.itemsize * n)
    raw = np.frombuffer(bins[v.get('buffer', 0)], np.uint8)
    at = start + np.arange(a['count'])[:, None] * stride + np.arange(dt.itemsize * n)
    out = np.frombuffer(raw[at].tobytes(), dt).reshape(a['count'], n)
    if a.get('normalized'): out = out / np.iinfo(dt).max
    return out

# ---------- ped, ghaas, patthar ----------
def nature(name, height, budget_wood=260, budget_leaf=520, leaf=None):
    j, bins = load(os.path.join(NATURE, name + '.gltf'))
    parts = []
    for p in [p for m in j['meshes'] for p in m['primitives']]:
        mat = j['materials'][p['material']]['name']
        pos = acc(j, bins, p['attributes']['POSITION']).astype(float)
        uv = acc(j, bins, p['attributes']['TEXCOORD_0']).astype(float)
        idx = acc(j, bins, p['indices'])[:, 0].astype(int).reshape(-1, 3)
        tex = {'Leaves_NormalTree': 'Leaves_NormalTree_C', 'Leaves_Pine': 'Leaf_Pine_C', 'Grass': 'Grass',
               'Leaves_TwistedTree': 'Leaves_TwistedTree_C', 'Flowers': 'Flowers', 'Leaves': 'Leaves', 'Rocks': 'Rocks_Diffuse'}.get(mat)
        if leaf and mat.startswith('Leaves'): tex = leaf
        if mat.startswith('Bark'):
            if len(idx) > budget_wood:
                pos, idx = fast_simplification.simplify(pos.astype(np.float32), idx, 1 - budget_wood / len(idx))
            parts.append((pos[idx], np.array([0.40, 0.30, 0.21]), None))
        elif mat == 'Rocks':
            parts.append((pos[idx], np.array([0.85, 0.83, 0.78]), cell(tex, uv[idx] % 1.0)))
        else:
            quads = idx[: len(idx) // 2 * 2].reshape(-1, 2, 3)  # patti = 2 triangle
            step = max(1.0, len(idx) / budget_leaf)
            keep = quads[(np.arange(0, len(quads), step)).astype(int)]
            t = pos[keep]  # (q, 2, 3, 3); bachi pattiyan badi karo taaki chhatri bhari rahe
            mid = t.mean((1, 2), keepdims=True)
            t = mid + (t - mid) * step ** 0.45
            tint = {'Grass': [0.72, 0.82, 0.45], 'Flowers': [1, 1, 1]}.get(mat, [0.80, 0.92, 0.62])
            parts.append((t.reshape(-1, 3, 3), np.array(tint), cell(tex, np.clip(uv[keep], 0, 1)).reshape(-1, 3, 2)))
    top = max(t[..., 1].max() for t, _, _ in parts)
    out = []
    for t, c, uv in parts:
        t = t * (height / top)
        n = None
        if uv is not None and name[:4] != 'Rock':  # pattiyon par roshni upar se, taaki kaali na lagein
            n = np.tile([0.2, 0.9, 0.3], (len(t), 3, 1))
        out.append(mesh(t, np.broadcast_to(c, (len(t), 3, 3)), uv, normals=n))
    return np.concatenate(out)

# ---------- character ----------
def quat_matrix(q):
    x, y, z, w = q / np.linalg.norm(q)
    return np.array([[1 - 2 * (y*y + z*z), 2 * (x*y - z*w), 2 * (x*z + y*w)],
                     [2 * (x*y + z*w), 1 - 2 * (x*x + z*z), 2 * (y*z - x*w)],
                     [2 * (x*z - y*w), 2 * (y*z + x*w), 1 - 2 * (x*x + y*y)]])

body, body_bins = load(os.path.join(CHARS, 'characters/Superhero_Male.glb'))
anim, anim_bins = load(os.path.join(CHARS, 'animations/UAL1.glb'))
NODE = {n.get('name'): i for i, n in enumerate(body['nodes'])}
PARENT = {c: i for i, n in enumerate(body['nodes']) for c in n.get('children', [])}
ANODE = {n.get('name'): i for i, n in enumerate(anim['nodes'])}

def pose(clip, frac):
    """animation `clip` ko `frac` par rok kar har haddi ki value (naam se)"""
    a = next(x for x in anim['animations'] if x['name'] == clip)
    end = max(acc(anim, anim_bins, s['input']).max() for s in a['samplers'])
    out = {}
    for c in a['channels']:
        s = a['samplers'][c['sampler']]
        times = acc(anim, anim_bins, s['input'])[:, 0]; vals = acc(anim, anim_bins, s['output']).astype(float)
        k = int(np.clip(np.searchsorted(times, end * frac, 'right') - 1, 0, len(times) - 1)); k2 = min(k + 1, len(times) - 1)
        f = 0 if k2 == k else float(np.clip((end * frac - times[k]) / (times[k2] - times[k]), 0, 1))
        v0, v1 = vals[k], vals[k2]
        path = c['target']['path']
        if path == 'rotation' and np.dot(v0, v1) < 0: v1 = -v1
        name = anim['nodes'][c['target']['node']].get('name')
        v = v0 * (1 - f) + v1 * f
        if path == 'translation':
            if name not in ('pelvis', 'root'): continue  # baaki haddiyon ki lambai character ki apni
            rest = np.array(anim['nodes'][ANODE[name]].get('translation', [0, 0, 0]))
            v = np.array(body['nodes'][NODE[name]].get('translation', [0, 0, 0])) + (v - rest)
        if path != 'scale': out.setdefault(name, {})[path] = v
    return out

def bones(values):
    memo = {}
    def g(i):
        if i not in memo:
            node = body['nodes'][i]; a = values.get(node.get('name'), {})
            m = np.eye(4)
            m[:3, :3] = quat_matrix(np.array(a.get('rotation', node.get('rotation', [0, 0, 0, 1])), float)) @ np.diag(node.get('scale', [1, 1, 1]))
            m[:3, 3] = a.get('translation', node.get('translation', [0, 0, 0]))
            memo[i] = g(PARENT[i]) @ m if i in PARENT else m
        return memo[i]
    return g

LOWER = ('pelvis', 'thigh', 'calf', 'foot', 'ball', 'root')
# palette: 1 shirt, 2 pant, 3 joote, 4 chamdi, 5 dhad, 6 baal, 7 dastane, 8 helmet, 9 backpack, 10 vest, 11 pouch/belt, 12 knee pad, 13 topi
def region(bone, p, top):
    if bone.startswith(('foot', 'ball')): return 3
    if bone.startswith('calf') and p[1] < top * 0.13: return 3
    if bone.startswith(('thigh', 'calf', 'pelvis')): return 2
    if bone.startswith(('spine_02', 'spine_03')): return 5
    if bone.startswith(('spine', 'clavicle', 'upperarm')): return 1
    if bone == 'Head' and (p[1] > top * 0.955 or (p[2] < -0.025 and p[1] > top * 0.91)): return 6
    if bone.startswith(('hand', 'thumb', 'index', 'middle', 'ring', 'pinky')): return 7
    return 4

# ---------- character ki texture: chamdi/chehra, aankh, baal ek hi 1024 me ----------
SLOT = {}  # material ka naam -> (x, y, naap) atlas me 0..1
char_atlas = Image.new('RGB', (1024, 1024), (255, 255, 255))
for m in body['materials']:
    ref = m.get('pbrMetallicRoughness', {}).get('baseColorTexture')
    if not ref: continue
    img = body['images'][body['textures'][ref['index']]['source']]
    v = body['bufferViews'][img['bufferView']]; o = v.get('byteOffset', 0)
    pic = Image.open(io.BytesIO(body_bins[0][o:o + v['byteLength']])).convert('RGB')
    x, y, size = (0, 0, 768) if 'Superhero' in m['name'] else (768, 0, 256) if 'Eye' in m['name'] else (768, 256, 256)
    char_atlas.paste(pic.resize((size, size), Image.LANCZOS), (x, y))
    SLOT[m['name']] = (x / 1024, y / 1024, size / 1024)
char_atlas.save(os.path.join(ASSETS, 'char.jpg'), quality=90)

# kapde ka asli normal map: silwatein + bunai (tile hota hai)
def waves(n, f, seed):
    r = np.random.default_rng(seed).random((f, f))
    big = cv2.resize(np.tile(r, (3, 3)).astype(np.float32), (n * 3, n * 3), interpolation=cv2.INTER_CUBIC)
    return big[n:2 * n, n:2 * n]
N = 512
yy, xx = np.mgrid[0:N, 0:N]
height = waves(N, 6, 1) * 9 + waves(N, 14, 2) * 4 + waves(N, 48, 3) * 0.8 + 0.35 * (np.sin(xx * np.pi / 2) + np.sin(yy * np.pi / 2))
gx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * 1.6; gy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * 1.6
nm = np.dstack([-gx, -gy, np.ones_like(gx)]); nm /= np.linalg.norm(nm, axis=2, keepdims=True)
Image.fromarray(((nm * 0.5 + 0.5) * 255).astype(np.uint8)).save(os.path.join(ASSETS, 'fabric_n.png'), optimize=True)

# ---------- gear: gol kone wale dibbe / gumbad, ek haddi se bandhe ----------
def blob(center, half, power=1.0, rows=7, cols=12, bottom=-1.0):
    """power < 1 = dibbe jaisa; bottom = 0 ho to sirf upar ka gumbad"""
    sp = lambda v: np.sign(v) * np.abs(v) ** power
    lat = np.linspace(np.arcsin(bottom), np.pi / 2, rows); lon = np.linspace(0, 2 * np.pi, cols + 1)
    pts = np.array([[[sp(np.cos(a)) * sp(np.cos(b)), sp(np.sin(a)), sp(np.cos(a)) * sp(np.sin(b))] for b in lon] for a in lat])
    pts = pts * half + center
    tris = []
    for r in range(rows - 1):
        for c in range(cols):
            a, b, d, e = pts[r, c], pts[r, c + 1], pts[r + 1, c], pts[r + 1, c + 1]
            tris += [[a, d, b], [b, d, e]]
    return np.array(tris)

def gear(pos, main, names):
    """body ke naap se gear: [(triangles, haddi, palette)]"""
    def box_of(prefix):
        q = pos[np.array([names[b].startswith(prefix) for b in main])]
        return q.min(0), q.max(0)
    out = []
    def add(tris, bone, reg): out.append((tris, names.index(bone), reg))
    lo, hi = box_of('Head'); c = (lo + hi) / 2; h = (hi - lo) / 2
    add(blob([c[0], c[1] + h[1] * 0.32, c[2] - 0.008], h * [1.2, 0.86, 1.14], 0.9, 6, 16, 0.0), 'Head', 8)   # helmet
    add(blob([c[0], c[1] + h[1] * 0.45, c[2]], h * [1.08, 0.66, 1.06], 1.0, 5, 14, 0.0), 'Head', 13)        # topi
    add(blob([c[0], c[1] + h[1] * 0.45, c[2] + h[2] * 1.15], [h[0] * 0.75, 0.008, h[2] * 0.6], 0.8, 4, 10), 'Head', 13)
    lo, hi = box_of(('spine_02', 'spine_03')); c = (lo + hi) / 2; h = (hi - lo) / 2
    front, back = hi[2], lo[2]
    add(blob([0, c[1], front - 0.015], [0.155, 0.16, 0.045], 0.35), 'spine_03', 10)   # aage ki plate
    add(blob([0, c[1], back + 0.02], [0.155, 0.17, 0.04], 0.35), 'spine_03', 10)     # peeche ki plate
    for x in (-0.095, 0.0, 0.095):
        add(blob([x, c[1] - 0.11, front + 0.035], [0.04, 0.062, 0.028], 0.3, 5, 8), 'spine_02', 11)  # magazine pouch
    for x in (-0.11, 0.11):  # kandhe ke patte
        add(blob([x, hi[1] - 0.035, c[2]], [0.028, 0.016, (front - back) / 2 + 0.012], 0.3, 4, 8), 'spine_03', 10)
    add(blob([0, c[1] - 0.01, back - 0.09], [0.14, 0.2, 0.09], 0.45), 'spine_03', 9)   # backpack
    add(blob([0, c[1] - 0.08, back - 0.185], [0.1, 0.085, 0.03], 0.35, 5, 8), 'spine_03', 9)
    lo, hi = box_of('pelvis'); c = (lo + hi) / 2; h = (hi - lo) / 2
    add(blob([0, hi[1] - 0.035, c[2]], [0.165, 0.028, h[2] + 0.018], 0.5, 4, 16), 'pelvis', 11)  # belt
    for side in ('l', 'r'):
        lo, hi = box_of('calf_' + side); c = (lo + hi) / 2
        add(blob([c[0], hi[1] - 0.045, hi[2] - 0.012], [0.052, 0.068, 0.035], 0.6, 5, 10), 'calf_' + side, 12)
    lo, hi = box_of('thigh_r'); c = (lo + hi) / 2
    add(blob([lo[0] - 0.005, c[1], c[2]], [0.035, 0.09, 0.05], 0.4, 5, 8), 'thigh_r', 11)   # holster
    return out

def character():
    skin = body['skins'][0]; names = [body['nodes'][n]['name'] for n in skin['joints']]
    parts = []  # (bind pos, joints, weights, tris, corner uv, material)
    everything = []
    for node in body['nodes']:
        if 'mesh' not in node: continue
        for p in body['meshes'][node['mesh']]['primitives']:
            at = p['attributes']
            pos = acc(body, body_bins, at['POSITION']).astype(np.float32)
            ids = acc(body, body_bins, at['JOINTS_0']).astype(int); w = acc(body, body_bins, at['WEIGHTS_0']).astype(float)
            idx = acc(body, body_bins, p['indices'])[:, 0].astype(int).reshape(-1, 3)
            uv = acc(body, body_bins, at['TEXCOORD_0']).astype(float)
            material = body['materials'][p['material']]['name']
            budget = 160 if 'Eye' in material else 320 if 'Hair' in material else 5200
            small, sidx = pos, idx
            if len(idx) > budget:
                uniq, inv = np.unique(np.round(pos, 4), axis=0, return_inverse=True)
                small, sidx = fast_simplification.simplify(uniq.astype(np.float32), inv.reshape(-1)[idx], 1 - budget / len(idx))
            # naye triangle ke kone ki uv: sabse paas wale purane triangle se
            centres = pos[idx].mean(1)
            near_tri = np.concatenate([np.argmin(((chunk[:, None] - centres[None]) ** 2).sum(-1), axis=1) for chunk in np.array_split(small[sidx].mean(1), 20)])
            a, b, c = (pos[idx[near_tri, k]] for k in range(3))
            e1, e2 = b - a, c - a
            d11 = (e1 * e1).sum(1); d12 = (e1 * e2).sum(1); d22 = (e2 * e2).sum(1)
            den = np.maximum(d11 * d22 - d12 * d12, 1e-14)
            corner = np.zeros((len(sidx), 3, 2))
            for k in range(3):
                q = small[sidx[:, k]] - a
                q1 = (q * e1).sum(1); q2 = (q * e2).sum(1)
                beta = np.clip((d22 * q1 - d12 * q2) / den, -0.3, 1.3); gamma = np.clip((d11 * q2 - d12 * q1) / den, -0.3, 1.3)
                t = uv[idx[near_tri]]
                corner[:, k] = t[:, 0] + beta[:, None] * (t[:, 1] - t[:, 0]) + gamma[:, None] * (t[:, 2] - t[:, 0])
            x, y, size = SLOT.get(material, (0.99, 0.99, 0.005))
            corner = np.clip(corner, 0.002, 0.998) * size + [x, y]
            near = np.concatenate([np.argmin(((chunk[:, None] - pos[None]) ** 2).sum(-1), axis=1) for chunk in np.array_split(small, 10)])
            parts.append((small.astype(float), ids[near], w[near], sidx, corner, material))
            everything.append((pos, ids, w))
    pos = np.concatenate([e[0] for e in everything]); ids = np.concatenate([e[1] for e in everything]); w = np.concatenate([e[2] for e in everything])
    main = ids[np.arange(len(ids)), w.argmax(1)]
    for tris, bone, reg in gear(pos, main, names):
        flat = tris.reshape(-1, 3)
        gids = np.zeros((len(flat), 4), int); gids[:, 0] = bone
        gw = np.zeros((len(flat), 4)); gw[:, 0] = 1
        # gear ki uv: lambai-chaudai se, taaki kapde ki bunai dikhe
        corner = np.stack([tris[..., 0] + tris[..., 2], tris[..., 1]], -1) * 0.9 % 1.0
        parts.append((flat, gids, gw, np.arange(len(flat)).reshape(-1, 3), corner, reg))
    ib = acc(body, body_bins, skin['inverseBindMatrices']).reshape(-1, 4, 4).transpose(0, 2, 1)
    return parts, skin['joints'], names, ib

PARTS, JOINTS, BONE_NAMES, INVERSE = character()

def bake(values, half=None):
    """pose me character; half: 'low' / 'up' / None (poora). Lautata hai (mesh, pelvis, haath)."""
    g = bones(values)
    jm = np.stack([g(n) @ INVERSE[k] for k, n in enumerate(JOINTS)])
    top = max(p[0][:, 1].max() for p in PARTS if isinstance(p[5], str))
    out = []
    for pos, ids, w, idx, corner, material in PARTS:
        h = np.c_[pos, np.ones(len(pos))]
        world = sum(w[:, k:k + 1] * np.einsum('nij,nj->ni', jm[ids[:, k]], h) for k in range(4))[:, :3]
        main = ids[np.arange(len(ids)), w.argmax(1)]
        if not isinstance(material, str): treg = np.full(len(idx), material)                 # gear
        elif 'Eye' in material: treg = np.zeros(len(idx), int)
        elif 'Hair' in material: treg = np.full(len(idx), 6)
        else:
            reg = np.array([region(BONE_NAMES[b], p, top) for b, p in zip(main, pos)])
            treg = np.median(reg[idx], axis=1).astype(int)
        low = np.array([BONE_NAMES[main[t[0]]].startswith(LOWER) for t in idx])
        keep = np.ones(len(idx), bool) if half is None else (low if half == 'low' else ~low)
        fn = np.cross(world[idx[:, 1]] - world[idx[:, 0]], world[idx[:, 2]] - world[idx[:, 0]])
        vn = np.zeros_like(world)
        # ek hi jagah wale vertex ka normal saajha, warna chehra pehlu-daar dikhta hai
        _, same = np.unique(np.round(pos, 4), axis=0, return_inverse=True)
        same = same.reshape(-1)
        acc_n = np.zeros((same.max() + 1, 3))
        for k in range(3): np.add.at(acc_n, same[idx[:, k]], fn)
        vn = acc_n[same]
        vn /= np.maximum(np.linalg.norm(vn, axis=1, keepdims=True), 1e-12)
        out.append(mesh(world[idx[keep]] * SCALE, np.ones((keep.sum(), 3, 3)), corner[keep], idx=treg[keep][:, None], normals=vn[idx[keep]]))
    rec = np.concatenate(out)
    pelvis = g(NODE['pelvis'])[:3, 3] * SCALE
    hand = g(NODE['hand_r'])[:3, 3] * 0.4 * SCALE + g(NODE['middle_01_r'])[:3, 3] * 0.6 * SCALE
    if half == 'up':
        rec['p'] -= pelvis.astype(np.float32); hand = hand - pelvis
    return rec, pelvis, hand

# khade character ki oonchai 1.8 m
_g = bones({})
_jm = np.stack([_g(n) @ INVERSE[k] for k, n in enumerate(JOINTS)])
_h = max(sum(w[:, k:k + 1] * np.einsum('nij,nj->ni', _jm[ids[:, k]], np.c_[pos, np.ones(len(pos))]) for k in range(4))[:, 1].max()
         for pos, ids, w, idx, corner, material in PARTS if isinstance(material, str))
SCALE = 1.8 / _h

# ---------- sab jodo ----------
base = base_models()
def old(i, **kw):
    t, c = base[i]
    return mesh(fit(t, **kw) if kw else t, c)

# order native.cpp ke enum Model se milna chahiye
models = [old(0), old(1), old(2), old(3), old(4),
          obj('Bed', 0.9), obj('Chair', 1.0), obj('Table', 0.8), obj('Closet', 2.0), old(9),
          old(10, length=0.34), old(11, length=0.95), old(12, length=1.05), old(13, height=0.3),
          obj('SofaDouble', 0.95), obj('BookCaseBooks', 1.9), obj('CoffeeTable', 0.45), obj('Lamp', 1.6), obj('Plant', 0.9)]
STATIC_PROPS = len(models)
# ped-patthar: world.h ke PropType ka order
models += [nature('CommonTree_1', 6.5), nature('CommonTree_3', 7.5), nature('Pine_1', 7.5),
           nature('Rock_Medium_1', 1.9), nature('Rock_Medium_2', 2.6), nature('Bush_Common', 1.1, budget_leaf=300, leaf='Leaves_NormalTree_C'),
           nature('Grass_Common_Tall', 0.6, budget_leaf=120), nature('Flower_3_Group', 0.55, budget_leaf=100),
           old(22, length=2.4), old(23, height=2.2), old(24, length=1.2, axis=0)]

header = ['// tools/make_models.py ne banaya; haath se mat badlo', '#pragma once', 'const int PROPS_AT = %d;' % STATIC_PROPS]
def clip(name, source, fracs, half):
    frames = [bake(pose(source, f), half) for f in fracs]
    header.append('const int %s_AT = %d, %s_N = %d;' % (name, len(models), name, len(frames)))
    models.extend(f[0] for f in frames)
    return frames

vec = lambda a: '{' + ', '.join('{%.3ff, %.3ff, %.3ff}' % tuple(v) for v in a) + '}'
steps = lambda n: [k / n for k in range(n)]
once = lambda n: [k / (n - 1) * 0.98 for k in range(n)]
low = []
low += clip('L_IDLE', 'Idle_Loop', [0], 'low')
low += clip('L_RUN', 'Jog_Fwd_Loop', steps(8), 'low')
low += clip('L_SIT', 'Crouch_Idle_Loop', [0], 'low')
low += clip('L_SNEAK', 'Crouch_Fwd_Loop', steps(6), 'low')
low += clip('L_JUMP', 'Jump_Loop', [0], 'low')
first_low = int(header[3].split('= ')[1].split(',')[0])
up = []
up += clip('U_AIM', 'Pistol_Aim_Neutral', [0], 'up')
up += clip('U_SHOOT', 'Pistol_Shoot', [0.1, 0.35], 'up')
up += clip('U_RELOAD', 'Pistol_Reload', once(6), 'up')
first_up = first_low + len(low)
pick = clip('F_PICK', 'PickUp_Table', once(5), None)
death = clip('F_DEATH', 'Death01', once(8), None)
header.append('const int LOW_AT = %d, UP_AT = %d;' % (first_low, first_up))
header.append('const float PELVIS[%d][3] = %s;' % (len(low), vec([f[1] for f in low])))
header.append('const float HAND[%d][3] = %s;' % (len(up), vec([f[2] for f in up])))
open(os.path.join(ROOT, 'app/src/main/cpp/anim_data.h'), 'w').write('\n'.join(header) + '\n')

with open(os.path.join(ASSETS, 'models.bin'), 'wb') as f:
    f.write(struct.pack('<I', len(models)))
    for rec in models:
        f.write(struct.pack('<I', len(rec))); f.write(rec.tobytes())
print(len(models), 'models,', os.path.getsize(os.path.join(ASSETS, 'models.bin')) // 1024, 'KB')
print('tris', [len(m) // 3 for m in models[STATIC_PROPS:STATIC_PROPS + 11]], 'body', len(models[first_low]) // 3 + len(models[first_up]) // 3)

# ---------- HDRI aasmaan: upar ka aadha hissa, tone-map karke ----------
hdr = cv2.imread(SKY, cv2.IMREAD_UNCHANGED)[:, :, ::-1].astype(float)
hdr = hdr * (0.55 / np.median(hdr[:hdr.shape[0] // 2].mean(-1)))
ldr = np.clip(hdr * (2.51 * hdr + 0.03) / (hdr * (2.43 * hdr + 0.59) + 0.14), 0, 1) ** (1 / 2.2)
Image.fromarray((cv2.resize(ldr[:ldr.shape[0] // 2], (1024, 256)) * 255).astype(np.uint8)).save(os.path.join(ASSETS, 'sky.jpg'), quality=88)
print('horizon', np.round(ldr[ldr.shape[0] // 2 - 12:ldr.shape[0] // 2 - 4].mean((0, 1)), 2))
