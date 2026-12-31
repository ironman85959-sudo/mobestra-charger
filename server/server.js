// Mobestra Charger match server. Server hi faisla karta hai (client sirf button bhejta hai).
const http = require('http');
const { WebSocketServer } = require('ws');
const W = require('./world');

const SIZE = 50;            // ek match me fighters
const SQUAD = 8;            // private room me dost
const MAP = 150;            // map ki radius (metre)
const VIEW = 60;            // itni doori tak ka hi data bhejo (bandwidth bachat)
const TICK = 0.05;          // 20 baar har second
const LOBBY_SECONDS = Number(process.env.LOBBY_SECONDS || 15);
const ROOM_WAIT = 600;      // private room itni der baad band
const MAX_SOCKETS = 100;

const crates = [];
for (let i = 0; i < 140; i++) {
  const a = i * 2.4, r = 10 + (i * 37) % (MAP - 15), s = 1.5 + (i % 3) * 0.6;
  const x = +(Math.cos(a) * r).toFixed(2), z = +(Math.sin(a) * r).toFixed(2);
  if (!W.houses.some(([hx, hz]) => Math.abs(x - hx) < 8.5 && Math.abs(z - hz) < 7)) crates.push([x, z, s]);
}
const solids = crates.map(([x, z, s]) => [x, z, s, s]);
for (const [hx, hz] of W.houses) for (const [x, z, w, d] of W.HOUSE_SOLIDS) solids.push([hx + x, hz + z, w, d]);

const inWall = (x, z, pad) => solids.some(([sx, sz, w, d]) => Math.abs(x - sx) < w / 2 + pad && Math.abs(z - sz) < d / 2 + pad);
const dist = (a, b) => Math.hypot(a.x - b.x, a.z - b.z);
const send = (ws, obj) => { if (ws.readyState === 1) ws.send(JSON.stringify(obj)); };

function freeSpot() {
  for (;;) {
    const a = Math.random() * Math.PI * 2, r = 10 + Math.random() * (MAP - 20);
    const x = Math.cos(a) * r, z = Math.sin(a) * r;
    if (!inWall(x, z, 1)) return { x, z };
  }
}

function makeLoot() {
  const loot = [];
  let n = 0;
  for (const [hx, hz] of W.houses) for (const [x, z] of W.HOUSE_LOOT) loot.push({ type: n++ % 5, x: hx + x, z: hz + z });
  for (let i = 0; i < 40; i++) loot.push({ type: i % 5, ...freeSpot() });
  return loot;
}

function move(u, dx, dz) {
  const { x, z } = u;
  if (Math.hypot(u.x + dx, u.z) < MAP && !inWall(u.x + dx, u.z, 0.4)) u.x += dx;
  if (Math.hypot(u.x, u.z + dz) < MAP && !inWall(u.x, u.z + dz, 0.4)) u.z += dz;
  u.moving = u.x !== x || u.z !== z;
}

// loot uthao; true = zameen se hata do
function take(u, item) {
  if (item.type === W.HEALTH) {
    if (u.hp >= 100) return false;
    u.hp = Math.min(100, u.hp + 50);
  } else if (item.type === W.AMMO) {
    if (u.ammo >= 90) return false;
    u.ammo = Math.min(90, u.ammo + 20);
  } else {
    const rank = [0, 2, 1];
    if (u.owned & (1 << item.type)) return false;
    u.owned |= 1 << item.type;
    if (rank[item.type] > rank[u.weapon]) u.weapon = item.type;
    u.ammo = Math.min(90, u.ammo + 10);
  }
  return true;
}

function switchGun(u) {
  for (let k = 1; k <= 3; k++) {
    const next = (u.weapon + k) % 3;
    if (u.owned & (1 << next)) { u.weapon = next; return; }
  }
}

class Room {
  constructor(code = null) {
    this.code = code;       // null = sabke liye khula match
    this.players = new Set();
    this.started = false;
    this.wait = code ? ROOM_WAIT : LOBBY_SECONDS;
    this.units = [];
    this.shots = [];
    this.loot = [];
    this.radius = MAP;
    this.ticks = 0;
  }

  get limit() { return this.code ? SQUAD : SIZE; }
  get host() { return this.players.values().next().value; }
  mates(a, b) { return !!this.code && a.human && b.human; }

  start() {
    this.started = true;
    this.loot = makeLoot();
    const humans = [...this.players];
    let base = null;
    for (let id = 0; id < SIZE; id++) {
      const ws = humans[id] || null;
      let spot = freeSpot();
      // dost ek saath utarte hain
      if (ws && this.code) {
        if (!base) base = spot;
        else for (let i = 0; i < 100; i++) {
          const p = { x: base.x + (Math.random() - 0.5) * 8, z: base.z + (Math.random() - 0.5) * 8 };
          if (!inWall(p.x, p.z, 0.5)) { spot = p; break; }
        }
      }
      const u = { id, ws, human: !!ws, ...spot, angle: 0, hp: 100, cool: 1, mx: 0, mz: 0, fire: false, aim: Math.PI, weapon: W.PISTOL, owned: 1, ammo: 24, moving: false,
        skin: ws ? ws.skin : Math.floor(Math.random() * 5) };
      if (ws) { ws.unit = u; send(ws, { t: 'welcome', id, walls: crates, houses: W.houses, map: MAP }); }
      this.units.push(u);
    }
  }

  alive() { return this.units.filter(u => u.hp > 0); }

  shoot(u, angle, weapon, damage) {
    for (let i = 0; i < weapon.pellets; i++) {
      const a = angle + (i - (weapon.pellets - 1) / 2) * weapon.spread;
      this.shots.push({ x: u.x, z: u.z, vx: Math.sin(a) * 38, vz: Math.cos(a) * 38, owner: u, damage, life: weapon.life });
    }
  }

  think(u, alive) {
    let target = null, best = 40;
    for (const o of alive) {
      if (o === u) continue;
      const d = dist(u, o);
      if (d < best) { best = d; target = o; }
    }
    const outside = Math.hypot(u.x, u.z) > this.radius - 3;
    u.moving = false;
    if (outside) u.angle = Math.atan2(-u.x, -u.z);
    else if (target) u.angle = Math.atan2(target.x - u.x, target.z - u.z);
    else if (Math.random() < 0.02) u.angle = Math.random() * Math.PI * 2;
    if (outside || !target || best > 12) move(u, Math.sin(u.angle) * 3.4 * TICK, Math.cos(u.angle) * 3.4 * TICK);
    if (target && best < 20 && u.cool <= 0) {
      this.shoot(u, u.angle + (Math.random() - 0.5) * 0.2, W.WEAPONS[W.PISTOL], 8);
      u.cool = 1.3 + Math.random();
    }
  }

  control(u, alive) {
    u.moving = false;
    const len = Math.hypot(u.mx, u.mz);
    if (len > 0.1) {
      const k = 8 * TICK / Math.max(1, len);
      move(u, u.mx * k, u.mz * k);
    }
    u.angle = u.aim;
    this.loot = this.loot.filter(item => !(dist(u, item) < 1.2 && take(u, item)));
    if (u.fire && u.cool <= 0 && u.ammo > 0) {
      const weapon = W.WEAPONS[u.weapon];
      // halki aim madad: sirf crosshair ke paas wale dushman par
      let shot = u.angle, best = 28;
      for (const o of alive) {
        if (o === u || this.mates(u, o)) continue;
        const d = dist(u, o), to = Math.atan2(o.x - u.x, o.z - u.z);
        if (d < best && Math.abs(Math.atan2(Math.sin(to - u.angle), Math.cos(to - u.angle))) < 0.15) { best = d; shot = to; }
      }
      this.shoot(u, shot, weapon, weapon.damage);
      u.cool = weapon.cool;
      u.ammo--;
    }
  }

  step() {
    if (!this.started) {
      this.wait -= TICK;
      if (!this.code && (this.wait <= 0 || this.players.size >= SIZE)) return this.start();
      if (this.code && this.wait <= 0) { for (const ws of this.players) ws.close(1000, 'room band'); return; }
      if (this.ticks++ % 20 === 0)
        for (const ws of this.players)
          send(ws, { t: 'lobby', players: this.players.size, seconds: Math.ceil(this.wait), code: this.code, host: ws === this.host });
      return;
    }
    this.radius = Math.max(15, this.radius - TICK * 0.45);
    const alive = this.alive();
    for (const u of alive) {
      u.cool -= TICK;
      if (u.ws) this.control(u, alive);
      else this.think(u, alive);
      if (Math.hypot(u.x, u.z) > this.radius) u.hp -= 7 * TICK;
    }
    for (const s of this.shots) {
      s.life -= TICK;
      // chhote kadam, taaki goli aadmi ke aar paar na nikle
      for (let i = 0; i < 4 && s.life > 0; i++) {
        s.x += s.vx * TICK / 4;
        s.z += s.vz * TICK / 4;
        if (inWall(s.x, s.z, 0)) { s.life = 0; break; }
        const victim = alive.find(u => u !== s.owner && u.hp > 0 && !this.mates(u, s.owner) && dist(u, s) < 0.8);
        if (victim) { victim.hp -= s.damage; s.life = 0; }
      }
    }
    this.shots = this.shots.filter(s => s.life > 0);

    const living = this.alive();
    const left = living.length;
    // squad tab jeetta hai jab koi dushman na bache; khule match me jab akela bache
    const over = this.code ? living.every(u => u.human) : left <= 1;
    for (const ws of this.players) {
      const u = ws.unit;
      if (u && !ws.done && (u.hp <= 0 || over)) {
        ws.done = true;
        send(ws, { t: 'end', win: u.hp > 0, place: u.hp > 0 ? 1 : left + 1 });
      }
    }
    if (this.ticks++ % 2 === 0) this.broadcast(left);
  }

  // binary format app/src/main/cpp/net.h padhta hai
  broadcast(left) {
    for (const ws of this.players) {
      const me = ws.unit;
      if (!me || ws.done || ws.readyState !== 1 || ws.bufferedAmount > 16384) continue;
      const units = this.units.filter(u => u.hp > 0 && dist(u, me) < VIEW);
      const shots = this.shots.filter(s => dist(s, me) < VIEW).slice(0, 255);
      const loot = this.loot.filter(l => dist(l, me) < VIEW).slice(0, 255);
      const b = Buffer.alloc(12 + units.length * 7 + shots.length * 5 + loot.length * 5);
      let o = b.writeUInt8(3, 0);
      o = b.writeUInt16LE(Math.round(this.radius * 100), o);
      for (const v of [left, Math.max(0, Math.ceil(me.hp)), me.id, me.weapon, me.ammo, me.owned, units.length]) o = b.writeUInt8(v, o);
      const at = p => { o = b.writeInt16LE(Math.round(p.x * 100), o); o = b.writeInt16LE(Math.round(p.z * 100), o); };
      for (const u of units) {
        o = b.writeUInt8(u.id, o);
        at(u);
        o = b.writeUInt8(Math.round((u.angle / (Math.PI * 2)) * 256) & 255, o);
        o = b.writeUInt8(u.weapon | (this.mates(u, me) ? 4 : 0) | (u.moving ? 8 : 0) | (u.skin << 4), o);
      }
      o = b.writeUInt8(shots.length, o);
      for (const s of shots) { at(s); o = b.writeUInt8(s.owner === me ? 1 : 0, o); }
      o = b.writeUInt8(loot.length, o);
      for (const l of loot) { o = b.writeUInt8(l.type, o); at(l); }
      ws.send(b);
    }
  }

  finished() {
    return this.players.size === 0 || (this.started && [...this.players].every(ws => ws.done));
  }
}

function startServer(port) {
  const rooms = new Set();
  let waiting = null;
  const server = http.createServer((req, res) => res.end('ok'));
  const wss = new WebSocketServer({ server, maxPayload: 256 });

  const newCode = () => {
    const letters = 'ABCDEFGHJKLMNPQRSTUVWXYZ23456789';
    for (;;) {
      const code = Array.from({ length: 5 }, () => letters[Math.floor(Math.random() * letters.length)]).join('');
      if (![...rooms].some(r => r.code === code)) return code;
    }
  };

  function join(ws, m) {
    ws.skin = Number.isInteger(m.skin) && m.skin >= 0 && m.skin < 5 ? m.skin : 0;
    let room;
    if (m.mode === 'create') { room = new Room(newCode()); rooms.add(room); }
    else if (m.mode === 'code') {
      const code = String(m.code || '').toUpperCase();
      room = [...rooms].find(r => r.code === code);
      const problem = !room ? 'Ye room code nahi mila' : room.started ? 'Match shuru ho chuka hai' : room.players.size >= room.limit ? 'Room bhar gaya' : null;
      if (problem) { send(ws, { t: 'error', msg: problem }); return ws.close(1000); }
    } else {
      if (!waiting || waiting.started || waiting.players.size >= SIZE) { waiting = new Room(); rooms.add(waiting); }
      room = waiting;
    }
    ws.room = room;
    room.players.add(ws);
    room.ticks = 0;   // sabko naya lobby haal turant
  }

  wss.on('connection', ws => {
    if (wss.clients.size > MAX_SOCKETS) return ws.close(1013, 'full');
    ws.on('message', data => {
      let m;
      try { m = JSON.parse(data); } catch { return; }
      if (!m) return;
      if (m.t === 'join') { if (!ws.room) join(ws, m); return; }
      const room = ws.room;
      if (!room) return;
      if (m.t === 'start') { if (room.code && !room.started && room.host === ws) room.start(); return; }
      const u = ws.unit;
      if (u && m.t === 'switch') return switchGun(u);
      if (!u || m.t !== 'in') return;
      const clamp = v => Number.isFinite(v) ? Math.max(-1, Math.min(1, v)) : 0;
      u.mx = clamp(m.x); u.mz = clamp(m.z); u.fire = m.f === true;
      if (Number.isFinite(m.a)) u.aim = Math.atan2(Math.sin(m.a), Math.cos(m.a));
    });
    ws.on('error', () => {});
    ws.on('close', () => {
      if (ws.room) ws.room.players.delete(ws);
      if (ws.unit) { ws.unit.ws = null; ws.unit.human = false; }   // jo nikal gaya use bot chalata hai
    });
  });

  const timer = setInterval(() => {
    for (const room of rooms) {
      room.step();
      if (room.finished()) { rooms.delete(room); if (waiting === room) waiting = null; }
    }
  }, TICK * 1000);
  server.on('close', () => clearInterval(timer));
  server.listen(port);
  return server;
}

module.exports = { startServer, Room, take, switchGun, inWall };
if (require.main === module) startServer(process.env.PORT || 10000);
