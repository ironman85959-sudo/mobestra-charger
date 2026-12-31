// Ghar, loot aur bandookein. app/src/main/cpp/world.h se hamesha milna chahiye.
const PISTOL = 0, RIFLE = 1, SHOTGUN = 2, AMMO = 3, HEALTH = 4, AMMO_R = 5, AMMO_S = 6,
  SMG = 7, SNIPER = 8, AMMO_SN = 9, SCOPE_RED = 10, SCOPE_2X = 11, SCOPE_4X = 12, SCOPE_8X = 13, LOOT_TYPES = 14;
const G_SMG = 3, G_SNIPER = 4, G_KNIFE = 5;
const WEAPONS = [
  { damage: 20, cool: 0.35, range: 38, pellets: 1, spread: 0 },
  { damage: 18, cool: 0.15, range: 42, pellets: 1, spread: 0 },
  { damage: 12, cool: 0.9, range: 16, pellets: 5, spread: 0.045 },
  { damage: 14, cool: 0.09, range: 30, pellets: 1, spread: 0 },
  { damage: 75, cool: 1.5, range: 60, pellets: 1, spread: 0 },
  { damage: 40, cool: 0.6, range: 2.4, pellets: 1, spread: 0 },
];
const MAG = [12, 30, 6, 25, 5, 0], RELOAD_TIME = [1.4, 2.0, 2.4, 1.6, 2.8, 0];
const AMMO_KIND = [0, 1, 2, 0, 3, -1], AMMO_MAX = [150, 120, 30, 20], AMMO_PACK = [30, 30, 8, 5];
const SCOPE_FITS = [0, 7, 1, 3, 14, 0];
const ammoKind = type => type === AMMO ? 0 : type === AMMO_R ? 1 : type === AMMO_S ? 2 : type === AMMO_SN ? 3 : -1;
const lootGun = type => type <= SHOTGUN ? type : type === SMG ? G_SMG : type === SNIPER ? G_SNIPER : -1;
const gunLoot = gun => gun <= SHOTGUN ? gun : gun === G_SMG ? SMG : SNIPER;

// jhola (world.h ka Arsenal)
const newBag = () => ({ gun: [-1, -1, PISTOL, G_KNIFE], scope: [0, 0, 0, 0], clip: [0, 0, MAG[PISTOL], 0], ammo: [36, 0, 0, 0], cur: 2 });
function takeInto(bag, type, drops) {
  const kind = ammoKind(type);
  if (kind >= 0) {
    if (bag.ammo[kind] >= AMMO_MAX[kind]) return false;
    bag.ammo[kind] = Math.min(AMMO_MAX[kind], bag.ammo[kind] + AMMO_PACK[kind]);
    return true;
  }
  if (type >= SCOPE_RED) {
    const level = type - SCOPE_RED + 1;
    for (const slot of [bag.cur, 0, 1, 2]) {
      const gun = bag.gun[slot];
      if (gun < 0 || !(SCOPE_FITS[gun] & (1 << (level - 1))) || bag.scope[slot] >= level) continue;
      if (bag.scope[slot]) drops.push(SCOPE_RED + bag.scope[slot] - 1);
      bag.scope[slot] = level;
      return true;
    }
    return false;
  }
  const g = lootGun(type);
  if (g < 0) return false;
  let slot = 2;
  if (g === PISTOL) { if (bag.gun[2] >= 0) return false; }
  else {
    if (bag.gun[0] === g || bag.gun[1] === g) return false;
    slot = bag.gun[0] < 0 ? 0 : bag.gun[1] < 0 ? 1 : bag.cur < 2 ? bag.cur : 0;
  }
  if (bag.gun[slot] >= 0) drops.push(gunLoot(bag.gun[slot]));
  if (bag.scope[slot] && !(SCOPE_FITS[g] & (1 << (bag.scope[slot] - 1)))) { drops.push(SCOPE_RED + bag.scope[slot] - 1); bag.scope[slot] = 0; }
  bag.gun[slot] = g;
  bag.clip[slot] = MAG[g];
  const k = AMMO_KIND[g];
  bag.ammo[k] = Math.min(AMMO_MAX[k], bag.ammo[k] + AMMO_PACK[k]);
  if (bag.cur >= 2) bag.cur = slot;
  return true;
}
const JUMP_TIME = 0.7, JUMP_HEIGHT = 0.8, PICK_TIME = 0.7, DEAD_TIME = 3, HEAD_BONUS = 2.5;
const RELOADING = 1, PICKING = 2, DEAD = 3;
const jumpHeight = left => left <= 0 ? 0 : 4 * JUMP_HEIGHT * (1 - left / JUMP_TIME) * (left / JUMP_TIME);

// ghar 18 x 12 m. [x, z, ghooma, kism: 0 deewar, 1 darwaza, 2 khidki]
const HOUSE_W = 9, HOUSE_D = 6, WALL_H = 3.6;
const HOUSE_WALLS = [
  [-7.5, 6, 1, 2], [-4.5, 6, 1, 0], [-1.5, 6, 1, 1], [1.5, 6, 1, 2], [4.5, 6, 1, 0], [7.5, 6, 1, 2],
  [-7.5, -6, 1, 0], [-4.5, -6, 1, 2], [-1.5, -6, 1, 2], [1.5, -6, 1, 1], [4.5, -6, 1, 2], [7.5, -6, 1, 0],
  [-9, -4.5, 0, 0], [-9, -1.5, 0, 2], [-9, 1.5, 0, 2], [-9, 4.5, 0, 0],
  [9, -4.5, 0, 0], [9, -1.5, 0, 2], [9, 1.5, 0, 2], [9, 4.5, 0, 0],
  [-3, -4.5, 0, 0], [-3, -1.5, 0, 1], [-3, 1.5, 0, 1], [-3, 4.5, 0, 0],
  [3, -4.5, 0, 0], [3, -1.5, 0, 1], [3, 1.5, 0, 0], [3, 4.5, 0, 0],
  [-7.5, 0, 1, 0], [-4.5, 0, 1, 0],
];
// [model, x, z, ghumav, chaudai, gehrai, oonchai]
const HOUSE_ITEMS = [
  [5, -7.4, 4.8, 0, 2.7, 1.7, 0.9], [8, -8.55, 1.4, 0, 0.5, 0.9, 2.0], [17, -3.6, 5.5, 0, 0.4, 0.4, 1.6],
  [5, -7.4, -4.8, 0, 2.7, 1.7, 0.9], [15, -8.55, -1.4, 0, 0.6, 1.0, 1.9], [18, -3.6, -5.3, 0, 0.5, 1.0, 0.9],
  [14, 2.25, 3.6, 2, 1.15, 2.1, 0.95], [16, 0.5, 3.6, 0, 1.0, 1.65, 0.45], [15, -2.55, -4.5, 0, 0.6, 1.0, 1.9],
  [7, 6.0, 0.5, 0, 1.45, 1.35, 0.8], [6, 6.0, -0.7, 0, 0.45, 0.45, 1.0], [6, 6.0, 1.7, 2, 0.45, 0.45, 1.0],
  [8, 8.55, 4.4, 2, 0.5, 0.9, 2.0], [15, 8.55, -4.0, 2, 0.6, 1.0, 1.9], [14, 5.6, 5.3, 1, 2.1, 1.15, 0.95],
];
const HOUSE_LOOT = [[-5.5, 3], [-5.5, -3], [0, -1], [6, -3], [7, 2.6]];

// ek ghar ki takkar wali cheezein [x, z, chaudai, gehrai, oonchai]
const HOUSE_SOLIDS = [];
for (const [x, z, turned, kind] of HOUSE_WALLS)
  for (const [along, len] of kind === 1 ? [[-1.3, 0.4], [1.3, 0.4]] : [[0, 3]])
    HOUSE_SOLIDS.push(turned ? [x + along, z, len, 0.3, WALL_H] : [x, z + along, 0.3, len, WALL_H]);
for (const [, x, z, , wide, deep, tall] of HOUSE_ITEMS) HOUSE_SOLIDS.push([x, z, wide, deep, tall]);
HOUSE_SOLIDS.push([5.6, -5.53, 3.0, 0.6, 0.9], [8.4, -5.45, 0.75, 0.7, 1.9]);  // rasoi ki slab, fridge

// goli: kandhe ke upar "pivot" se nikli lakeer (world.h ka aimRay / hitBody / clearPath)
const PIVOT_H = [1.95, 1.4, 0.7], SIDE = 0.9;
const HEAD_H = [1.66, 1.15, 0.42], HEAD_R = 0.2, BODY_TOP = [1.46, 0.95, 0.36], BODY_R = [0.42, 0.45, 0.6];
function aimRay(x, y, z, yaw, pitch, stance, side = SIDE) {
  const c = Math.cos(pitch);
  return { x: x - Math.cos(yaw) * side, y: PIVOT_H[stance] + y, z: z + Math.sin(yaw) * side, dx: Math.sin(yaw) * c, dy: Math.sin(pitch), dz: Math.cos(yaw) * c };
}
function hitBody(r, x, y, z, stance) {
  const ox = x - r.x, oy = y + HEAD_H[stance] - r.y, oz = z - r.z;
  const t = ox * r.dx + oy * r.dy + oz * r.dz;
  if (t > 0 && ox * ox + oy * oy + oz * oz - t * t < HEAD_R * HEAD_R) return { t, head: true };
  const a = r.dx * r.dx + r.dz * r.dz, b = ox * r.dx + oz * r.dz, c = ox * ox + oz * oz - BODY_R[stance] ** 2;
  const disc = b * b - a * c;
  if (disc < 0) return null;
  const out = (b + Math.sqrt(disc)) / a;
  for (let s = Math.max(0, (b - Math.sqrt(disc)) / a); s <= out; s += 0.05) {
    const at = r.y + r.dy * s;
    if (at >= y && at <= y + BODY_TOP[stance]) return { t: s, head: false };
  }
  return null;
}
function clearPath(solids, ax, ay, az, bx, by, bz) {
  let stop = 1;
  const dx = bx - ax, dy = by - ay, dz = bz - az;
  for (const [x, z, w, d, h] of solids) {
    let lo = 0, hi = stop;
    const slab = (from, delta, min, max) => {
      if (Math.abs(delta) < 1e-6) return from >= min && from <= max;
      let a = (min - from) / delta, b = (max - from) / delta;
      if (a > b) [a, b] = [b, a];
      lo = Math.max(lo, a); hi = Math.min(hi, b);
      return lo <= hi;
    };
    if (slab(ax, dx, x - w / 2, x + w / 2) && slab(az, dz, z - d / 2, z + d / 2) && slab(ay, dy, -1, h)) stop = lo;
  }
  if (by < 0 && dy < 0) stop = Math.min(stop, ay / -dy);
  return stop;
}

const MAP = 300; // map ki radius (metre)
const BAZAAR = 0, VILLAGE = 1, ROCKS = 2, FOREST = 3, DEPOT = 4, LAKE = 5, CAMP = 6; // world.h ke AreaKind
const areas = [ // naam, x, z, kism, kitne ghar
  ['Mobestra City', 0, 0, BAZAAR, 0], ['Dhaan Nagar', 140, 0, VILLAGE, 6], ['Patthar Tila', -140, 0, ROCKS, 2],
  ['Jungle Basti', 0, 140, FOREST, 3], ['Lakdi Godown', 0, -140, DEPOT, 3], ['Neel Jheel', 100, 100, LAKE, 2],
  ['Tambu Camp', -100, -100, CAMP, 1], ['Upar Gaon', -100, 100, VILLAGE, 4], ['Niche Gaon', 100, -100, VILLAGE, 4],
  ['Sheher Chowk', -210, 130, BAZAAR, 6], ['Purana Qila', 210, 130, ROCKS, 6], ['Railway Godown', -210, -130, DEPOT, 6],
  ['Nadi Ghat', 210, -130, LAKE, 2], ['Fauji Camp', 0, 240, CAMP, 2], ['Aam Bagicha', 0, -240, FOREST, 5],
];
const houseSpots = [[-22, -20], [22, -20], [-22, 20], [22, 20], [0, -34], [0, 34]];
const houses = [];
for (const [, cx, cz, kind, count] of areas)
  for (let i = 0; i < count; i++) {
    const [dx, dz] = houseSpots[kind === LAKE || kind === CAMP ? i + 4 : i];
    houses.push([cx + dx, cz + dz]);
  }

houses.push([-18, 12], [18, 12]); // city ke ghar

// ped-patthar: 0-2 ped, 3-4 patthar, 5 jhaadi, 6 ghaas, 7 phool, 8 lattha, 9 tambu, 10 aag
// ---------- Mobestra City (world.h se milna chahiye) ----------
const CITY_BUILDINGS = [[-56, -56, 22, 22, 12, 0], [-18, -56, 18, 18, 12, 1], [18, -57, 20, 20, 6, 2], [56, -56, 22, 20, 11, 1], [-58, -18, 16, 18, 11, 2], [-19, -19, 16, 16, 11, 0], [19, -18, 18, 16, 12, 1], [57, -18, 20, 18, 6, 0], [-56, 12, 20, 10, 6, 2], [56, 12, 20, 10, 11, 0], [-56, 43, 22, 9, 8, 2], [56, 43, 22, 9, 11, 1]];
const CITY_CARS = [[-2.8, -12, 0, 0], [2.8, -27, 0, 1], [-38.8, 14, 0, 2], [38.8, -48, 0, 3], [33.2, -10, 0, 4], [-16, -33.2, 1, 1], [20, 2.8, 1, 0], [-52, -38.8, 1, 2], [2.8, 46, 0, 3], [-33.2, -60, 0, 4], [48, 51.2, 1, 0], [-20, 56.8, 1, 1]];
const CITY_LOOT = [[0, -36], [-36, 0], [36, 0], [0, -60], [-48, -36], [48, -36], [-18, 0], [18, -36], [0, 18], [-36, 48], [36, 48], [-10, 43], [14, 43], [0, 66], [-24, 70], [30, 68], [-60, 0], [60, 0]];
const BRIDGES = [-36, 0, 36], RIVER_Z = 30, RIVER_HALF = 7, RIVER_LONG = 90, BRIDGE_HALF = 5;
const CITY_SOLIDS = [];
for (const [x, z, w, d, h] of CITY_BUILDINGS) CITY_SOLIDS.push([x, z, w, d, h]);
for (const [x, z, turn] of CITY_CARS) CITY_SOLIDS.push([x, z, turn ? 4.4 : 2.0, turn ? 2.0 : 4.4, 1.5]);
{
  let from = -RIVER_LONG;
  for (let i = 0; i <= 3; i++) {
    const to = i < 3 ? BRIDGES[i] - BRIDGE_HALF : RIVER_LONG;
    CITY_SOLIDS.push([(from + to) / 2, RIVER_Z, to - from, RIVER_HALF * 2, 0]);
    if (i < 3) from = BRIDGES[i] + BRIDGE_HALF;
  }
}
const cityClear = (x, z, pad) =>
  ![-36, 0, 36].some(r => Math.abs(x - r) < 6 + pad && Math.abs(z) < 76) &&
  ![-36, 0, 54].some(r => Math.abs(z - r) < 6 + pad && Math.abs(x) < 76) &&
  !CITY_BUILDINGS.some(([bx, bz, w, d]) => Math.abs(x - bx) < w / 2 + 1 + pad && Math.abs(z - bz) < d / 2 + 1 + pad) &&
  Math.abs(z - RIVER_Z) > RIVER_HALF + 1 + pad;
const inCity = (x, z) => Math.abs(x) < 80 && z > -80 && z < 86;
function bridgeWaypoint(x, z, tx, tz) {
  if ((z - RIVER_Z) * (tz - RIVER_Z) >= 0 || Math.abs(x) > RIVER_LONG) return [tx, tz];
  let best = BRIDGES[0];
  for (const b of BRIDGES) if (Math.abs(x - b) < Math.abs(x - best)) best = b;
  const side = z > RIVER_Z ? 1 : -1;
  return [best, RIVER_Z + (Math.abs(x - best) > 2 ? side : -side) * (RIVER_HALF + 3)];
}

const PROP_SOLID = [0.35, 0.4, 0.4, 1.3, 1.1, 0, 0, 0, 1.1, 1.4, 0];
const PROP_TALL = [99, 99, 99, 1.7, 2.4, 0, 0, 0, 0.6, 2.0, 0];
let seed = 7;
const rand = () => (seed = (seed * 48271) % 2147483647) / 2147483647; // har baar ek jaisa map
const props = [];
function cluster(cx, cz, count, spread, types) {
  for (let i = 0; i < count; i++) {
    const r = Math.sqrt(rand()) * spread, t = rand() * Math.PI * 2, s = 0.8 + rand() * 0.5;
    const x = +(cx + Math.cos(t) * r).toFixed(1), z = +(cz + Math.sin(t) * r).toFixed(1), type = types[i % types.length];
    const pad = PROP_SOLID[type] * s + 1.2;
    if (Math.hypot(x, z) > MAP - 3) continue;
    if (inCity(x, z)) continue;
    if (houses.some(([hx, hz]) => Math.abs(x - hx) < HOUSE_W + pad && Math.abs(z - hz) < HOUSE_D + pad)) continue;
    if (PROP_SOLID[type] && areas.some(a => a[3] === LAKE && Math.hypot(x - a[1], z - a[2]) < 12)) continue;
    props.push([type, x, z, +s.toFixed(2)]);
  }
}
cluster(0, 140, 190, 45, [0, 1, 2, 5]);
cluster(-140, 0, 80, 40, [3, 4, 3]);
cluster(0, -140, 25, 30, [8, 5]);
cluster(-100, -100, 14, 18, [9, 10, 8]);
cluster(100, 100, 14, 24, [9, 0, 10]);
cluster(0, -240, 90, 40, [0, 1, 5]);
cluster(210, 130, 30, 40, [3, 4]);
cluster(0, 240, 16, 22, [9, 10, 8]);
cluster(-210, -130, 25, 30, [8, 5]);
cluster(0, 0, 650, MAP, [0, 2, 5, 3, 1]);
cluster(0, 0, 2000, MAP, [6, 6, 7, 6, 6]);

// park aur jungle
for (let i = 0, placed = 0; i < 4000 && placed < 260; i++) {
  const park = i % 5 === 0;
  const x = +(rand() * (park ? 62 : 150) - (park ? 31 : 75)).toFixed(1), z = +(park ? 39 + rand() * 10 : 60 + rand() * 26).toFixed(1);
  const type = park ? [0, 6, 7, 5, 6][placed % 5] : [0, 2, 1, 5, 6, 0, 2][placed % 7], s = +(0.8 + rand() * 0.4).toFixed(2);
  if (!cityClear(x, z, PROP_SOLID[type] * s)) continue;
  props.push([type, x, z, s]);
  placed++;
}

module.exports = { newBag, takeInto, lootGun, ammoKind, AMMO_KIND, AMMO_MAX, AMMO_PACK, SCOPE_FITS, G_SMG, G_SNIPER, G_KNIFE, SMG, SNIPER, AMMO_SN, SCOPE_RED, SCOPE_2X, SCOPE_4X, SCOPE_8X,  CITY_BUILDINGS, CITY_CARS, CITY_LOOT, CITY_SOLIDS, BRIDGES, inCity, cityClear, bridgeWaypoint, PISTOL, RIFLE, SHOTGUN, AMMO, HEALTH, AMMO_R, AMMO_S, LOOT_TYPES, WEAPONS, HOUSE_SOLIDS, HOUSE_LOOT, houses, MAP, areas, props, PROP_SOLID, PROP_TALL,
  MAG, RELOAD_TIME, JUMP_TIME, PICK_TIME, DEAD_TIME, HEAD_BONUS, RELOADING, PICKING, DEAD, jumpHeight, HOUSE_W, HOUSE_D, HOUSE_WALLS, HOUSE_ITEMS,
  PIVOT_H, aimRay, hitBody, clearPath };
