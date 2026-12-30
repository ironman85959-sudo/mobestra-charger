// 50 nakli players ek saath: match shuru hota hai? data kitna jaata hai?
process.env.LOBBY_SECONDS = '2';
const assert = require('assert');
const fs = require('fs');
const WebSocket = require('ws');
const { startServer } = require('./server');

const SECONDS = 20;
const server = startServer(0);
server.on('listening', () => {
  let bytes = 0, welcomes = 0, snaps = 0, ids = new Set(), biggest = null;
  const clients = Array.from({ length: 50 }, () => {
    const ws = new WebSocket(`ws://127.0.0.1:${server.address().port}`);
    ws.on('message', (data, binary) => {
      bytes += data.length;
      if (binary) { snaps++; if (!biggest || data.length > biggest.length) biggest = data; return; }
      const m = JSON.parse(data);
      if (m.t === 'welcome') { welcomes++; ids.add(m.id); }
    });
    return ws;
  });
  const input = setInterval(() => clients.forEach(ws => ws.readyState === 1 &&
    ws.send(JSON.stringify({ t: 'in', x: Math.random() - 0.5, z: Math.random() - 0.5, f: true }))), 66);
  const cpu = process.cpuUsage();
  setTimeout(() => {
    const used = process.cpuUsage(cpu);
    assert.strictEqual(welcomes, 50);
    assert.strictEqual(ids.size, 50);
    assert(snaps > 1000);
    if (process.argv[2]) fs.writeFileSync(process.argv[2], biggest);
    console.log(`ok: 50 players, ${(bytes / 1e6).toFixed(2)} MB / ${SECONDS}s, CPU ${((used.user + used.system) / 1e4 / SECONDS).toFixed(0)}% (test clients samet)`);
    clearInterval(input);
    clients.forEach(ws => ws.close());
    server.close();
    process.exit(0);
  }, SECONDS * 1000);
});
