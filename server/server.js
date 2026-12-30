// Mobestra Charger match server. Server hi faisla karta hai (client sirf button bhejta hai).
const http = require('http');
const { WebSocketServer } = require('ws');

const SIZE = 50;            // ek match me fighters
const MAP = 150;            // map ki radius (metre)
const VIEW = 60;            // itni doori tak ka hi data bhejo (bandwidth bachat)
const TICK = 0.05;          // 20 baar har second
const LOBBY_SECONDS = Number(process.env.LOBBY_SECONDS || 15);
const MAX_SOCKETS = 100;

const walls = [];
for (let i = 0; i < 140; i++) {
  const a = i * 2.4, r = 10 + (i * 37) % (MAP - 15);
  walls.push([+(Math.cos(a) * r).toFixed(2), +(Math.sin(a) * r).toFixed(2), 3 + i % 4]);
}
const inWall = (x, z, pad) => walls.some(([wx, wz, s]) => Math.abs(x - wx) < s / 2 + pad && Math.abs(z - wz) < s / 2 + pad);
const dist = (a, b) => Math.hypot(a.x - b.x, a.z - b.z);
const send = (ws, obj) => { if (ws.readyState === 1) ws.send(JSON.stringify(obj)); };

function freeSpot() {
  for (;;) {
    const a = Math.random() * Math.PI * 2, r = 10 + Math.random() * (MAP - 20);
    const x = Math.cos(a) * r, z = Math.sin(a) * r;
    if (!inWall(x, z, 1)) return { x, z };
  }
}

function move(u, dx, dz) {
  if (Math.hypot(u.x + dx, u.z) < MAP && !inWall(u.x + dx, u.z, 0.4)) u.x += dx;
  if (Math.hypot(u.x, u.z + dz) < MAP && !inWall(u.x, u.z + dz, 0.4)) u.z += dz;
}

class Room {
  constructor() {
    this.players = new Set();
    this.started = false;
    this.wait = LOBBY_SECONDS;
    this.units = [];
    this.shots = [];
    this.radius = MAP;
    this.ticks = 0;
  }

  start() {
    this.started = true;
    const humans = [...this.players];
    for (let id = 0; id < SIZE; id++) {
      const ws = humans[id] || null;
      const u = { id, ws, ...freeSpot(), angle: 0, hp: 100, cool: 1, mx: 0, mz: 0, fire: false, aim: Math.PI };
      if (ws) { ws.unit = u; send(ws, { t: 'welcome', id, walls, map: MAP }); }
      this.units.push(u);
    }
  }

  alive() { return this.units.filter(u => u.hp > 0); }

  shoot(u, angle) {
    const s = Math.sin(angle), c = Math.cos(angle);
    this.shots.push({ x: u.x + s, z: u.z + c, vx: s * 38, vz: c * 38, owner: u.id, life: 1.1 });
  }

  think(u, alive) {
    let target = null, best = 40;
    for (const o of alive) {
      if (o === u) continue;
      const d = dist(u, o);
      if (d < best) { best = d; target = o; }
    }
    const outside = Math.hypot(u.x, u.z) > this.radius - 3;
    if (outside) u.angle = Math.atan2(-u.x, -u.z);
    else if (target) u.angle = Math.atan2(target.x - u.x, target.z - u.z);
    else if (Math.random() < 0.02) u.angle = Math.random() * Math.PI * 2;
    if (outside || !target || best > 12) move(u, Math.sin(u.angle) * 3.4 * TICK, Math.cos(u.angle) * 3.4 * TICK);
    if (target && best < 20 && u.cool <= 0) {
      this.shoot(u, Math.atan2(target.x - u.x, target.z - u.z) + (Math.random() - 0.5) * 0.2);
      u.cool = 1.3 + Math.random();
    }
  }

  step() {
    if (!this.started) {
      this.wait -= TICK;
      if (this.wait <= 0 || this.players.size >= SIZE) return this.start();
      if (this.ticks++ % 20 === 0)
        for (const ws of this.players) send(ws, { t: 'lobby', players: this.players.size, seconds: Math.ceil(this.wait) });
      return;
    }
    this.radius = Math.max(15, this.radius - TICK * 0.45);
    const alive = this.alive();
    for (const u of alive) {
      u.cool -= TICK;
      if (!u.ws) this.think(u, alive);
      else {
        const len = Math.hypot(u.mx, u.mz);
        if (len > 0.1) {
          const k = 8 * TICK / Math.max(1, len);
          move(u, u.mx * k, u.mz * k);
        }
        u.angle = u.aim;
        if (u.fire && u.cool <= 0) {
          // halki aim madad: sirf crosshair ke paas wale dushman par
          let shot = u.angle, best = 28;
          for (const o of alive) {
            const d = dist(u, o), to = Math.atan2(o.x - u.x, o.z - u.z);
            const off = Math.atan2(Math.sin(to - u.angle), Math.cos(to - u.angle));
            if (o !== u && d < best && Math.abs(off) < 0.15) { best = d; shot = to; }
          }
          this.shoot(u, shot);
          u.cool = 0.25;
        }
      }
      if (Math.hypot(u.x, u.z) > this.radius) u.hp -= 7 * TICK;
    }
    for (const s of this.shots) {
      s.life -= TICK;
      // chhote kadam, taaki goli aadmi ke aar paar na nikle
      for (let i = 0; i < 4 && s.life > 0; i++) {
        s.x += s.vx * TICK / 4;
        s.z += s.vz * TICK / 4;
        if (inWall(s.x, s.z, 0)) { s.life = 0; break; }
        const victim = alive.find(u => u.id !== s.owner && u.hp > 0 && dist(u, s) < 0.8);
        if (victim) { victim.hp -= this.units[s.owner].ws ? 20 : 8; s.life = 0; }
      }
    }
    this.shots = this.shots.filter(s => s.life > 0);

    const left = this.alive().length;
    for (const ws of this.players) {
      const u = ws.unit;
      if (u && !ws.done && (u.hp <= 0 || left <= 1)) {
        ws.done = true;
        send(ws, { t: 'end', win: u.hp > 0, place: u.hp > 0 ? 1 : left + 1 });
      }
    }
    if (this.ticks++ % 2 === 0) this.broadcast(left);
  }

  // binary: type, radius, alive, hp, n, n*(id,x,z,angle), m, m*(x,z,mine)
  broadcast(left) {
    for (const ws of this.players) {
      const me = ws.unit;
      if (!me || ws.done || ws.readyState !== 1 || ws.bufferedAmount > 16384) continue;
      const units = this.units.filter(u => u.hp > 0 && dist(u, me) < VIEW);
      const shots = this.shots.filter(s => dist(s, me) < VIEW).slice(0, 255);
      const b = Buffer.alloc(8 + units.length * 6 + shots.length * 5);
      b.writeUInt8(1, 0);
      b.writeUInt16LE(Math.round(this.radius * 100), 1);
      b.writeUInt8(left, 3);
      b.writeUInt8(Math.max(0, Math.ceil(me.hp)), 4);
      b.writeUInt8(me.id, 5);
      let o = 6;
      o = b.writeUInt8(units.length, o);
      for (const u of units) {
        o = b.writeUInt8(u.id, o);
        o = b.writeInt16LE(Math.round(u.x * 100), o);
        o = b.writeInt16LE(Math.round(u.z * 100), o);
        o = b.writeUInt8(Math.round((u.angle / (Math.PI * 2)) * 256) & 255, o);
      }
      o = b.writeUInt8(shots.length, o);
      for (const s of shots) {
        o = b.writeInt16LE(Math.round(s.x * 100), o);
        o = b.writeInt16LE(Math.round(s.z * 100), o);
        o = b.writeUInt8(s.owner === me.id ? 1 : 0, o);
      }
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

  wss.on('connection', ws => {
    if (wss.clients.size > MAX_SOCKETS) return ws.close(1013, 'full');
    if (!waiting || waiting.started || waiting.players.size >= SIZE) { waiting = new Room(); rooms.add(waiting); }
    const room = waiting;
    room.players.add(ws);
    ws.on('message', data => {
      let m;
      try { m = JSON.parse(data); } catch { return; }
      const u = ws.unit;
      if (!u || !m || m.t !== 'in') return;
      const clamp = v => Number.isFinite(v) ? Math.max(-1, Math.min(1, v)) : 0;
      u.mx = clamp(m.x); u.mz = clamp(m.z); u.fire = m.f === true;
      if (Number.isFinite(m.a)) u.aim = Math.atan2(Math.sin(m.a), Math.cos(m.a));
    });
    ws.on('error', () => {});
    ws.on('close', () => {
      room.players.delete(ws);
      if (ws.unit) ws.unit.ws = null;   // jo nikal gaya use bot chalata hai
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

module.exports = { startServer };
if (require.main === module) startServer(process.env.PORT || 10000);
