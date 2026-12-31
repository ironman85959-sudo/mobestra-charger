// 50 nakli players, private room, aur loot ke test
process.env.LOBBY_SECONDS = '2';
const assert = require('assert');
const fs = require('fs');
const WebSocket = require('ws');
const W = require('./world');
const { startServer, take, select, inWall } = require('./server');

// loot ke niyam: do badi bandook, pistol, chaaku; scope sirf jispar lage
const u = { hp: 40, meds: 1, bag: W.newBag() };
assert(take(u, { type: W.HEALTH }) && u.meds === 2);
assert(take(u, { type: W.AMMO }) && u.bag.ammo[0] === 66);
assert(take(u, { type: W.AMMO_R }) && u.bag.ammo[1] === 30);
assert(!take(u, { type: W.SCOPE_4X }), 'pistol par scope nahi');
assert(take(u, { type: W.RIFLE }) && u.bag.cur === 0 && u.bag.gun[0] === 1);
assert(take(u, { type: W.SCOPE_4X }) && u.bag.scope[0] === 3);
assert(!take(u, { type: W.SCOPE_2X }), 'bada scope pehle se hai');
assert(take(u, { type: W.SNIPER }) && u.bag.gun[1] === W.G_SNIPER && u.bag.cur === 0);
assert(take(u, { type: W.SCOPE_8X }) && u.bag.scope[1] === 4 && u.bag.scope[0] === 3);
const drops = [];
assert(take(u, { type: W.SHOTGUN }, drops) && u.bag.gun[0] === 2);
assert.deepStrictEqual(drops, [W.RIFLE, W.SCOPE_4X]);
assert(!take(u, { type: W.PISTOL }) && !take(u, { type: W.SNIPER }));
select(u, 1); assert(u.bag.cur === 1);
select(u, 3); assert(u.bag.cur === 3);
select(u, 9); assert(u.bag.cur === 3);
// ghar ke darwaze khule hain, andar ka loot deewar me nahi
for (const [hx, hz] of W.houses) {
  assert(!inWall(hx - 1.5, hz + W.HOUSE_D, 0.4) && !inWall(hx + 1.5, hz - W.HOUSE_D, 0.4), 'darwaza band');
  for (const [x, z] of W.HOUSE_LOOT) assert(!inWall(hx + x, hz + z, 0.3), 'loot deewar me');
}

// app (world.h) aur server (world.js) ki takkar ek jaisi
const header = fs.readFileSync(__dirname + '/../app/src/main/cpp/world.h', 'utf8');
const table = name => {
  const body = header.match(new RegExp(name + '(?:\\[\\w*\\])? = (\\{[^{}]*\\}|\\{(?:\\s*\\{[^{}]*\\},?(?:\\s*//.*)?)*\\s*\\})'))[1];
  return body.replace(/(\d)f/g, '$1').match(/-?\d+(\.\d+)?/g).map(Number);
};
assert.deepStrictEqual(table('HOUSE_WALLS'), W.HOUSE_WALLS.flat(), 'deewar alag');
assert.deepStrictEqual(table('HOUSE_ITEMS'), W.HOUSE_ITEMS.flat(), 'furniture alag');
assert.deepStrictEqual(table('PROP_SOLID'), W.PROP_SOLID);
assert.deepStrictEqual(table('PROP_TALL'), W.PROP_TALL);
assert.deepStrictEqual(table('MAG'), W.MAG);
assert.deepStrictEqual(table('PIVOT_H'), W.PIVOT_H);
assert.deepStrictEqual(table('CITY_BUILDINGS'), W.CITY_BUILDINGS.flat(), 'imarat alag');
assert.deepStrictEqual(table('CITY_CARS'), W.CITY_CARS.flat(), 'gaadi alag');
assert.deepStrictEqual(table('CITY_LOOT'), W.CITY_LOOT.flat());
assert.deepStrictEqual(table('BRIDGES'), W.BRIDGES);
// pul par raasta khula, paani band
for (const x of W.BRIDGES) assert(!inWall(x, 30, 0.4), 'pul band');
assert(inWall(18, 30, 0.4) && inWall(-18, 30, 0.4), 'paani khula');
for (const [x, z] of W.CITY_LOOT) assert(!inWall(x, z, 0.3), `city loot andar ${x},${z}`);
for (const [x, z, s] of W.CITY_SOLIDS) assert(s !== undefined);
assert(!inWall(0, 0, 0.5));
// hall se har kamre tak raasta (chalne wale ka aadha naap 0.4)
{
  const [hx, hz] = W.houses[0], seen = new Set(), queue = [[0, 0]], step = 0.25;
  while (queue.length) {
    const [i, k] = queue.pop(), key = i + ',' + k;
    if (seen.has(key) || Math.abs(i * step) > 8.6 || Math.abs(k * step) > 5.6 || inWall(hx + i * step, hz + k * step, 0.4)) continue;
    seen.add(key);
    queue.push([i + 1, k], [i - 1, k], [i, k + 1], [i, k - 1]);
  }
  for (const [x, z] of W.HOUSE_LOOT) assert(seen.has(Math.round(x / step) + ',' + Math.round(z / step)), `kamra band ${x},${z}`);
}
// headshot sirf sar par
{
  const ray = height => W.aimRay(0, height - W.PIVOT_H[0], 0, 0, 0, 0, 0);
  assert(W.hitBody(ray(1.66), 0, 0, 10, 0).head);
  assert(!W.hitBody(ray(1.1), 0, 0, 10, 0).head);
  assert(!W.hitBody(ray(2.2), 0, 0, 10, 0));
  assert(!W.hitBody(ray(1.66), 0, 0, 10, 2), 'lete hue ke upar se nikle');
  assert(W.clearPath([[0, 5, 2, 0.3, 3.6]], 0, 1.4, 0, 0, 1.4, 10) < 0.6, 'deewar goli roke');
  assert(W.clearPath([[0, 5, 2, 2, 0.9]], 0, 1.4, 0, 0, 1.4, 10) === 1, 'neechi cheez ke upar se');
}

const SECONDS = 20;
const server = startServer(0);
server.on('listening', () => {
  const url = `ws://127.0.0.1:${server.address().port}`;
  const client = (join, onText, onBinary) => {
    const ws = new WebSocket(url);
    ws.on('open', () => ws.send(JSON.stringify({ t: 'join', ...join })));
    ws.on('message', (d, binary) => binary ? onBinary && onBinary(d, ws) : onText(JSON.parse(d), ws));
    return ws;
  };

  // private room: banao, code se judo, host start kare
  const squad = { welcomes: 0, mates: 0, error: null };
  const onSquad = (m, ws) => {
    if (m.t === 'lobby' && ws.isHost === undefined) {
      ws.isHost = m.host;
      if (m.host) client({ mode: 'code', code: m.code }, onSquad, mateFlag);
    } else if (m.t === 'lobby' && ws.isHost && m.players === 2) ws.send('{"t":"start"}');
    else if (m.t === 'welcome') squad.welcomes++;
  };
  const mateFlag = d => {
    for (let i = 0, o = 17; i < d[16]; i++, o += 10) if (d[o + 6] & 4) squad.mates++;
  };
  client({ mode: 'create' }, onSquad, mateFlag);
  client({ mode: 'code', code: 'XXXXX' }, m => { if (m.t === 'error') squad.error = m.msg; });

  let bytes = 0, welcomes = 0, snaps = 0, ids = new Set(), biggest = Buffer.alloc(0), clients, input;
  setTimeout(() => {
    clients = Array.from({ length: 50 }, () => client({ mode: 'quick' },
      m => { bytes += 100; if (m.t === 'welcome') { welcomes++; ids.add(m.id); } },
      d => { bytes += d.length; snaps++; if (d.length > biggest.length) biggest = d; }));
    input = setInterval(() => clients.forEach(ws => ws.readyState === 1 &&
      ws.send(JSON.stringify({ t: 'in', x: Math.random() - 0.5, z: Math.random() - 0.5, f: true, a: Math.random() * 6 }))), 66);
  }, 4000);

  setTimeout(() => {
    assert.strictEqual(squad.welcomes, 2, 'squad shuru nahi hua');
    assert(squad.mates > 0, 'dost mate nahi dikha');
    assert(squad.error, 'galat code par error nahi');
    assert.strictEqual(welcomes, 50);
    assert.strictEqual(ids.size, 50);
    assert(snaps > 1000);
    if (process.argv[2]) fs.writeFileSync(process.argv[2], biggest);
    console.log(`ok: 50 players + private room, ${(bytes / 1e6).toFixed(2)} MB`);
    clearInterval(input);
    server.close();
    process.exit(0);
  }, SECONDS * 1000);
});
