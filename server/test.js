// 50 nakli players, private room, aur loot ke test
process.env.LOBBY_SECONDS = '2';
const assert = require('assert');
const fs = require('fs');
const WebSocket = require('ws');
const W = require('./world');
const { startServer, take, switchGun, inWall } = require('./server');

// loot ke niyam
const u = { hp: 40, ammo: [0, 0, 0], weapon: W.PISTOL, owned: 1, meds: 1 };
assert(take(u, { type: W.HEALTH }) && u.meds === 2);
assert(take(u, { type: W.AMMO }) && u.ammo[0] === 12 && u.ammo[1] === 0);
assert(take(u, { type: W.AMMO_R }) && u.ammo[1] === 30 && u.ammo[0] === 12);
assert(take(u, { type: W.AMMO_S }) && u.ammo[2] === 8);
u.ammo[2] = W.AMMO_MAX[2]; assert(!take(u, { type: W.AMMO_S }));
assert(take(u, { type: W.RIFLE }) && u.weapon === W.RIFLE);
assert(take(u, { type: W.SHOTGUN }) && u.weapon === W.RIFLE && !take(u, { type: W.SHOTGUN }));
switchGun(u); assert(u.weapon === W.SHOTGUN);
switchGun(u); assert(u.weapon === W.PISTOL);
// ghar ke darwaze khule hain, andar ka loot deewar me nahi
for (const [hx, hz] of W.houses) {
  assert(!inWall(hx - 1.5, hz + 4.5, 0.4) && !inWall(hx + 1.5, hz - 4.5, 0.4), 'darwaza band');
  for (const [x, z] of W.HOUSE_LOOT) assert(!inWall(hx + x, hz + z, 0.3), 'loot deewar me');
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
    for (let i = 0, o = 12; i < d[11]; i++, o += 8) if (d[o + 6] & 4) squad.mates++;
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
