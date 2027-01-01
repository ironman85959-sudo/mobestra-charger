// Mobestra Charger match server. Server hi faisla karta hai (client sirf button bhejta hai).
const http = require('http');
const { WebSocketServer } = require('ws');
const W = require('./world');

const SIZE = 50;            // ek match me fighters
const SQUAD = 8;            // private room me dost
const MAP = W.MAP;          // map ki radius (metre)
const SPEED = [1, 0.55, 0.25]; // khada, baitha, leta
const TRACER = 90;
const VIEW = 60;            // itni doori tak ka hi data bhejo (bandwidth bachat)
const TICK = 0.05;          // 20 baar har second
const LOBBY_SECONDS = Number(process.env.LOBBY_SECONDS || 15);
const ROOM_WAIT = 600;      // private room itni der baad band
const MAX_SOCKETS = 100;

const crates = [];
for (let i = 0; i < 220; i++) {
  const a = i * 2.4, r = 10 + (i * 37) % (MAP - 15), s = 1.5 + (i % 3) * 0.6;
  const x = +(Math.cos(a) * r).toFixed(2), z = +(Math.sin(a) * r).toFixed(2);
  if (Math.hypot(x, z) > 8 && !W.inCity(x, z) && !W.houses.some(([hx, hz]) => Math.abs(x - hx) < 11.5 && Math.abs(z - hz) < 8.5)) crates.push([x, z, s]);
}
const solids = crates.map(([x, z, s]) => [x, z, s, s, Math.min(s, 1.4)]);
for (const [hx, hz] of W.houses) for (const [x, z, w, d, h] of W.HOUSE_SOLIDS) solids.push([hx + x, hz + z, w, d, h]);

solids.push(...W.CITY_SOLIDS);
for (const [type, x, z, s] of W.props) if (W.PROP_SOLID[type]) solids.push([x, z, W.PROP_SOLID[type] * s * 2, W.PROP_SOLID[type] * s * 2, W.PROP_TALL[type] * s]);

// jaali (grid): har takkar par sirf aas-paas ki cheezein dekho (server kamzor hai)
const CELL = 10, grid = new Map(), key = (i, k) => (i + 100) * 1000 + (k + 100);
for (const box of solids) {
  const [x, z, w, d] = box;
  for (let i = Math.floor((x - w / 2 - 1) / CELL); i <= Math.floor((x + w / 2 + 1) / CELL); i++)
    for (let k = Math.floor((z - d / 2 - 1) / CELL); k <= Math.floor((z + d / 2 + 1) / CELL); k++) {
      if (!grid.has(key(i, k))) grid.set(key(i, k), []);
      grid.get(key(i, k)).push(box);
    }
}
function inWall(x, z, pad) { // pad 1 metre se kam ya barabar
  const near = grid.get(key(Math.floor(x / CELL), Math.floor(z / CELL)));
  return !!near && near.some(([sx, sz, w, d]) => Math.abs(x - sx) < w / 2 + pad && Math.abs(z - sz) < d / 2 + pad);
}
// lakeer ke raaste ke khano ki cheezein hi jaancho
function sight(ax, ay, az, bx, by, bz) {
  const near = new Set(), steps = Math.ceil(Math.hypot(bx - ax, bz - az) / (CELL / 4)) + 1;
  for (let i = 0; i <= steps; i++) {
    const cell = grid.get(key(Math.floor((ax + (bx - ax) * i / steps) / CELL), Math.floor((az + (bz - az) * i / steps) / CELL)));
    if (cell) for (const box of cell) near.add(box);
  }
  return W.clearPath(near, ax, ay, az, bx, by, bz);
}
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
  for (const [hx, hz] of W.houses) for (const [x, z] of W.HOUSE_LOOT) loot.push({ type: n++ % W.LOOT_TYPES, x: hx + x, z: hz + z });
  for (const [x, z] of W.CITY_LOOT) loot.push({ type: n++ % W.LOOT_TYPES, x, z });
  for (let i = 0; i < 150; i++) loot.push({ type: i % W.LOOT_TYPES, ...freeSpot() });
  return loot;
}

function move(u, dx, dz) {
  const { x, z } = u;
  if (Math.hypot(u.x + dx, u.z) < MAP && !inWall(u.x + dx, u.z, 0.4)) u.x += dx;
  if (Math.hypot(u.x, u.z + dz) < MAP && !inWall(u.x, u.z + dz, 0.4)) u.z += dz;
  u.moving = u.x !== x || u.z !== z;
}

// loot uthao; true = zameen se hata do. drops = jo haath se chhoota
function take(u, item, drops = []) {
  if (item.type === W.HEALTH) {
    if (u.meds >= 3) return false;
    u.meds++;
    return true;
  }
  const before = u.bag.cur, held = u.bag.gun[before];
  if (!W.takeInto(u.bag, item.type, drops)) return false;
  if (u.bag.cur !== before || u.bag.gun[u.bag.cur] !== held) u.reload = 0;
  return true;
}

function select(u, slot) {
  if (!Number.isInteger(slot) || slot < 0 || slot > 3 || slot === u.bag.cur || u.bag.gun[slot] < 0) return;
  u.bag.cur = slot;
  u.reload = 0;
  u.cool = 0.35;
}
const weaponOf = u => u.bag ? u.bag.gun[u.bag.cur] : W.PISTOL;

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
    this.fly = 6; // parachute: itne second koi hil/maar nahi sakta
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
      const u = { id, ws, human: !!ws, ...spot, angle: 0, hp: 100, cool: 1, mx: 0, mz: 0, fire: false, aim: Math.PI, bag: W.newBag(), pitch: -0.04, jump: 0, reload: 0, picking: 0, dead: 0, pick: 0, moving: false,
        skin: ws ? ws.skin : Math.floor(Math.random() * 5), meds: 1, healing: 0, stance: 0, flash: 0 };
      if (ws) { ws.unit = u; send(ws, { t: 'welcome', id, walls: crates, v: 7, houses: W.houses, props: W.props, areas: W.areas.map(a => a.slice(0, 4)), map: MAP }); }
      this.units.push(u);
    }
  }

  alive() { return this.units.filter(u => u.hp > 0); }

  // ek goli: ray par sabse pehla dushman; beech me deewar na ho to lagti hai
  bullet(u, ray, alive, range, damage) {
    let victim = null, best = range, head = false;
    for (const o of alive) {
      if (o === u || o.hp <= 0 || this.mates(u, o) || Math.abs(o.x - u.x) > range || Math.abs(o.z - u.z) > range) continue;
      const hit = W.hitBody(ray, o.x, W.jumpHeight(o.jump), o.z, o.stance);
      if (hit && hit.t < best) { best = hit.t; victim = o; head = hit.head; }
    }
    const fromY = W.jumpHeight(u.jump) + W.PIVOT_H[u.stance] - 0.5;
    const ex = ray.x + ray.dx * best, ey = ray.y + ray.dy * best, ez = ray.z + ray.dz * best;
    const open = sight(u.x, fromY, u.z, ex, ey, ez);
    if (victim && open > 0.98) {
      const d = Math.round(head ? damage * W.HEAD_BONUS : damage);
      const kill = victim.hp <= d;
      victim.hp -= d;
      if (u.ws) send(u.ws, { t: 'hit', x: +victim.x.toFixed(2), z: +victim.z.toFixed(2), d, k: kill, h: head });
    }
    const dx = ex - u.x, dy = ey - fromY, dz = ez - u.z, len = Math.hypot(dx, dy, dz);
    if (len > 0.5 && range > 3) this.shots.push({ x: u.x, y: fromY, z: u.z, vx: dx / len * TRACER, vy: dy / len * TRACER, vz: dz / len * TRACER, owner: u, life: len * open / TRACER });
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
    if (outside || !target || best > 12) {
      const [wx, wz] = target ? W.bridgeWaypoint(u.x, u.z, target.x, target.z) : [null, null];
      const go = target && !outside ? Math.atan2(wx - u.x, wz - u.z) : u.angle;
      move(u, Math.sin(go) * 3.4 * TICK, Math.cos(go) * 3.4 * TICK);
    }
    if (target && best < 20 && u.cool <= 0) {
      u.flash = 0.15;
      const yaw = Math.atan2(target.x - u.x, target.z - u.z) + (Math.random() - 0.5) * 0.14;
      const pitch = Math.atan2(1.1 - W.PIVOT_H[0], best) + (Math.random() - 0.5) * 0.12;
      this.bullet(u, W.aimRay(u.x, 0, u.z, yaw, pitch, 0, 0), alive, 30, 8);
      u.cool = 1.3 + Math.random();
    }
  }

  control(u, alive) {
    u.moving = false;
    const len = Math.hypot(u.mx, u.mz);
    if (len > 0.1) {
      const k = 8 * TICK / Math.max(1, len) * (u.healing > 0 ? 0.4 : SPEED[u.stance]);
      move(u, u.mx * k, u.mz * k);
    }
    u.angle = u.aim;
    let wanted = null, near = 2;
    if (u.pick > 0)
      for (const item of this.loot)
        if (W.lootGun(item.type) >= 0 && dist(u, item) < near) { near = dist(u, item); wanted = item; }
    const dropped = [];
    this.loot = this.loot.filter(item => {
      const auto = W.lootGun(item.type) < 0;
      if (!(auto ? dist(u, item) < 1.2 : item === wanted)) return true;
      const drops = [];
      if (!take(u, item, drops)) return true;
      for (const type of drops) dropped.push({ type, x: u.x + Math.sin(u.angle) * 1.5, z: u.z + Math.cos(u.angle) * 1.5 });
      if (!auto) { u.picking = W.PICK_TIME; u.pick = 0; }
      return false;
    });
    this.loot.push(...dropped);
    u.pick = Math.max(0, u.pick - TICK);
    if (u.healing > 0) {
      u.healing -= TICK;
      if (u.healing <= 0) { u.hp = Math.min(100, u.hp + 60); u.meds--; u.healing = 0; }
    }
    const bag = u.bag, slot = bag.cur, g = bag.gun[slot], kind = W.AMMO_KIND[g], blade = g === W.G_KNIFE;
    if (u.reload > 0) {
      u.reload -= TICK;
      if (u.reload <= 0) {
        const add = Math.min(W.MAG[g] - bag.clip[slot], bag.ammo[kind]);
        bag.clip[slot] += add; bag.ammo[kind] -= add; u.reload = 0;
      }
    } else if (!blade && (u.wantReload || bag.clip[slot] === 0) && bag.clip[slot] < W.MAG[g] && bag.ammo[kind] > 0) u.reload = W.RELOAD_TIME[g];
    u.wantReload = false;
    if (u.fire && u.healing <= 0 && u.reload <= 0 && u.cool <= 0 && (blade || bag.clip[slot] > 0)) {
      const weapon = W.WEAPONS[g], side0 = blade ? 0 : undefined;
      u.flash = 0.15;
      // bahut halki aim madad: sirf daayein-bayein
      let yaw = u.angle, best = blade ? 0.6 : 0.04;
      const straight = W.aimRay(u.x, 0, u.z, yaw, 0, u.stance, side0);
      for (const o of alive) {
        if (o === u || o.hp <= 0 || this.mates(u, o) || dist(u, o) > weapon.range) continue;
        const to = Math.atan2(o.x - straight.x, o.z - straight.z) - u.angle, off = Math.atan2(Math.sin(to), Math.cos(to));
        if (Math.abs(off) < best) { best = Math.abs(off); yaw = u.angle + off; }
      }
      for (let i = 0; i < weapon.pellets; i++) {
        const side = i - (weapon.pellets - 1) / 2;
        const ray = W.aimRay(u.x, W.jumpHeight(u.jump), u.z, yaw + side * weapon.spread, (blade ? -0.2 : u.pitch) + (i % 2 ? 0.5 : -0.5) * weapon.spread, u.stance, side0);
        this.bullet(u, ray, alive, weapon.range, weapon.damage);
      }
      u.cool = weapon.cool;
      if (!blade) bag.clip[slot]--;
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
    if (this.fly > 0) {
      this.fly -= TICK;
      if (this.ticks++ % 2 === 0) this.broadcast(this.alive().length);
      return;
    }
    this.radius = Math.max(15, this.radius - TICK * 0.55);
    const alive = this.alive();
    for (const u of alive) {
      u.cool -= TICK;
      u.flash -= TICK;
      u.jump = Math.max(0, u.jump - TICK);
      u.picking = Math.max(0, u.picking - TICK);
      if (u.hp <= 0) continue;
      if (u.ws) this.control(u, alive);
      else this.think(u, alive);
      if (Math.hypot(u.x, u.z) > this.radius) u.hp -= 7 * TICK;
    }
    for (const u of this.units) if (u.hp <= 0) u.dead += TICK;
    for (const s of this.shots) { s.life -= TICK; s.x += s.vx * TICK; s.y += s.vy * TICK; s.z += s.vz * TICK; }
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
      const units = this.units.filter(u => u.dead < W.DEAD_TIME && dist(u, me) < VIEW);
      const shots = this.shots.filter(s => dist(s, me) < VIEW).slice(0, 255);
      const loot = this.loot.filter(l => dist(l, me) < VIEW).slice(0, 255);
      const b = Buffer.alloc(19 + units.length * 10 + shots.length * 6 + loot.length * 5);
      let o = b.writeUInt8(7, 0);
      o = b.writeUInt16LE(Math.round(this.radius * 100), o);
      const bag = me.bag, kind = W.AMMO_KIND[weaponOf(me)];
      const slots = bag.gun.map((g, i) => (g + 1) | (bag.scope[i] << 4));
      for (const v of [left, Math.max(0, Math.ceil(me.hp)), me.id, weaponOf(me), bag.clip[bag.cur], kind < 0 ? 0 : bag.ammo[kind], bag.cur, ...slots, me.meds, me.healing > 0 ? Math.floor((1 - me.healing / 3) * 100) + 1 : 0, units.length]) o = b.writeUInt8(v, o);
      const at = p => { o = b.writeInt16LE(Math.round(p.x * 100), o); o = b.writeInt16LE(Math.round(p.z * 100), o); };
      const part = (timeLeft, total) => Math.max(0, Math.min(31, Math.floor((1 - timeLeft / total) * 32)));
      for (const u of units) {
        o = b.writeUInt8(u.id, o);
        at(u);
        o = b.writeUInt8(Math.round((u.angle / (Math.PI * 2)) * 256) & 255, o);
        o = b.writeUInt8((this.mates(u, me) ? 4 : 0) | (u.moving ? 8 : 0) | (u.skin << 4) | (u.flash > 0 ? 128 : 0), o);
        o = b.writeUInt8(u.stance | (weaponOf(u) << 2), o);
        o = b.writeUInt8(Math.round(W.jumpHeight(u.jump) * 100), o);
        const act = u.hp <= 0 ? W.DEAD | (part(1 - Math.min(1, u.dead), 1) << 3)
          : u.reload > 0 ? W.RELOADING | (part(u.reload, W.RELOAD_TIME[weaponOf(u)]) << 3)
          : u.picking > 0 ? W.PICKING | (part(u.picking, W.PICK_TIME) << 3) : 0;
        o = b.writeUInt8(act, o);
      }
      o = b.writeUInt8(shots.length, o);
      for (const s of shots) {
        at(s);
        o = b.writeUInt8(Math.max(0, Math.min(255, Math.round(s.y * 20))), o);
        const turn = Math.round((Math.atan2(s.vx, s.vz) / (Math.PI * 2)) * 128) & 127;
        o = b.writeUInt8((s.owner === me ? 1 : 0) | (turn << 1), o);
      }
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
      const code = (typeof m.code === 'string' ? m.code : '').toUpperCase();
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
    ws.on('error', () => {});
    ws.alive = true;
    ws.on('pong', () => { ws.alive = true; });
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
      if (m.t === 'ping') { ws.send(JSON.stringify({ t: 'pong', at: Number(m.at) || 0 })); return; }
      if (u && m.t === 'pick') { u.pick = 0.5; return; }
      if (u && m.t === 'switch') return select(u, m.s);
      if (u && m.t === 'reload') { u.wantReload = true; return; }
      if (u && m.t === 'jump') { if (u.hp > 0 && u.jump <= 0 && u.stance === 0 && u.healing <= 0) u.jump = W.JUMP_TIME; return; }
      if (u && m.t === 'heal') { if (u.healing <= 0 && u.meds > 0 && u.hp < 100) u.healing = 3; return; }
      if (!u || m.t !== 'in') return;
      const clamp = v => Number.isFinite(v) ? Math.max(-1, Math.min(1, v)) : 0;
      u.mx = clamp(m.x); u.mz = clamp(m.z); u.fire = m.f === true;
      u.stance = m.s === 1 || m.s === 2 ? m.s : 0;
      if (Number.isFinite(m.p)) u.pitch = Math.max(-0.6, Math.min(0.5, m.p));
      if (Number.isFinite(m.a)) u.aim = Math.atan2(Math.sin(m.a), Math.cos(m.a));
    });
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
  // mare hue connection hatao
  const beat = setInterval(() => {
    for (const ws of wss.clients) {
      if (!ws.alive) { ws.terminate(); continue; }
      ws.alive = false;
      ws.ping();
    }
  }, 30000);
  server.on('close', () => { clearInterval(timer); clearInterval(beat); });
  server.listen(port);
  return server;
}

module.exports = { startServer, Room, take, select, inWall };
if (require.main === module) startServer(process.env.PORT || 10000);
