// Ghar, loot aur bandookein. app/src/main/cpp/world.h se hamesha milna chahiye.
const PISTOL = 0, RIFLE = 1, SHOTGUN = 2, AMMO = 3, HEALTH = 4, AMMO_R = 5, AMMO_S = 6, LOOT_TYPES = 7;
// har bandook ki apni goliyan (AMMO = pistol wali)
const AMMO_MAX = [60, 120, 30], AMMO_PACK = [12, 30, 8];
const ammoGun = type => type === AMMO ? PISTOL : type === AMMO_R ? RIFLE : type === AMMO_S ? SHOTGUN : -1;
const WEAPONS = [
  { damage: 20, cool: 0.35, life: 1.0, pellets: 1, spread: 0 },
  { damage: 18, cool: 0.15, life: 1.1, pellets: 1, spread: 0 },
  { damage: 12, cool: 0.9, life: 0.4, pellets: 5, spread: 0.09 },
];
const HOUSE_SOLIDS = [ // x, z, chaudai, gehrai
  [-4.3, 4.5, 3.4, 0.3], [2.8, 4.5, 6.4, 0.3],
  [-2.8, -4.5, 6.4, 0.3], [4.3, -4.5, 3.4, 0.3],
  [-6, 0, 0.3, 9], [6, 0, 0.3, 9],
  [-4.9, -2.7, 1.5, 2.9], [4.2, -3.8, 2.2, 1.1], [3.9, 2.0, 1.6, 1.6],
];
const HOUSE_LOOT = [[-1.5, 0], [0.5, -2.4], [4.5, -0.5]];

const MAP = 300; // map ki radius (metre)
const BAZAAR = 0, VILLAGE = 1, ROCKS = 2, FOREST = 3, DEPOT = 4, LAKE = 5, CAMP = 6; // world.h ke AreaKind
const areas = [ // naam, x, z, kism, kitne ghar
  ['Beech Bazaar', 0, 0, BAZAAR, 4], ['Dhaan Nagar', 140, 0, VILLAGE, 6], ['Patthar Tila', -140, 0, ROCKS, 2],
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

// ped-patthar: 0-2 ped, 3-4 patthar, 5 jhaadi, 6 ghaas, 7 phool, 8 lattha, 9 tambu, 10 aag
const PROP_SOLID = [0.35, 0.4, 0.4, 1.3, 1.1, 0, 0, 0, 1.1, 1.4, 0];
let seed = 7;
const rand = () => (seed = (seed * 48271) % 2147483647) / 2147483647; // har baar ek jaisa map
const props = [];
function cluster(cx, cz, count, spread, types) {
  for (let i = 0; i < count; i++) {
    const r = Math.sqrt(rand()) * spread, t = rand() * Math.PI * 2, s = 0.8 + rand() * 0.5;
    const x = +(cx + Math.cos(t) * r).toFixed(1), z = +(cz + Math.sin(t) * r).toFixed(1), type = types[i % types.length];
    const pad = PROP_SOLID[type] * s + 1.2;
    if (Math.hypot(x, z) > MAP - 3) continue;
    if (houses.some(([hx, hz]) => Math.abs(x - hx) < 6 + pad && Math.abs(z - hz) < 4.5 + pad)) continue;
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
cluster(0, 0, 2000, MAP, [6, 6, 7, 6, 5]);

module.exports = { PISTOL, RIFLE, SHOTGUN, AMMO, HEALTH, AMMO_R, AMMO_S, LOOT_TYPES, AMMO_MAX, AMMO_PACK, ammoGun, WEAPONS, HOUSE_SOLIDS, HOUSE_LOOT, houses, MAP, areas, props, PROP_SOLID };
