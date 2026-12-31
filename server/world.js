// Ghar, loot aur bandookein. app/src/main/cpp/world.h se hamesha milna chahiye.
const PISTOL = 0, RIFLE = 1, SHOTGUN = 2, AMMO = 3, HEALTH = 4;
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

// 4 gaon (chaar disha me) aur beech me 2 ghar
const houses = [];
for (const [cx, cz] of [[75, 0], [-75, 0], [0, 75], [0, -75]])
  for (const [dx, dz] of [[-11, -10], [11, -10], [-11, 10], [11, 10]]) houses.push([cx + dx, cz + dz]);
houses.push([0, 16], [0, -16]);

module.exports = { PISTOL, RIFLE, SHOTGUN, AMMO, HEALTH, WEAPONS, HOUSE_SOLIDS, HOUSE_LOOT, houses };
