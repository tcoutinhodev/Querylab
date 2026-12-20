// Servidor de desenvolvimento: serve web/ e liga o browser ao motor em C.
// POST /api {"cmd":"insert 5"} -> uma linha de JSON do build/dblens-repl
const http = require('http');
const fs = require('fs');
const path = require('path');
const { spawn } = require('child_process');
const readline = require('readline');

const ROOT = path.join(__dirname, '..');
const WEB = path.join(ROOT, 'web');
const PORT = Number(process.env.PORT) || 5173;
const TYPES = { '.html': 'text/html', '.css': 'text/css', '.js': 'text/javascript', '.svg': 'image/svg+xml' };

const engine = spawn(path.join(ROOT, 'build', 'dblens-repl'), [], { stdio: ['pipe', 'pipe', 'inherit'] });
engine.on('exit', code => { console.error('motor terminou', code); process.exit(1); });
const waiting = [];
readline.createInterface({ input: engine.stdout }).on('line', line => { const w = waiting.shift(); if (w) w(line); });
const first = new Promise(r => waiting.push(r)); // resposta inicial (reset)

let queue = first;
function ask(cmd) {
  const run = () => new Promise(resolve => { waiting.push(resolve); engine.stdin.write(cmd + '\n'); });
  queue = queue.then(run, run);
  return queue;
}

const ALLOWED = /^(insert|delete|search) -?\d{1,9}$|^reset$/;

http.createServer((req, res) => {
  if (req.method === 'POST' && req.url === '/api') {
    let body = '';
    req.on('data', d => { body += d; if (body.length > 200) req.destroy(); });
    req.on('end', async () => {
      let cmd;
      try { cmd = JSON.parse(body).cmd; } catch { cmd = null; }
      if (typeof cmd !== 'string' || !ALLOWED.test(cmd)) { res.writeHead(400).end('{"error":"cmd invalido"}'); return; }
      const out = await ask(cmd);
      res.writeHead(200, { 'Content-Type': 'application/json' }).end(out);
    });
    return;
  }
  const rel = req.url.split('?')[0];
  const file = path.normalize(path.join(WEB, rel === '/' ? 'index.html' : rel));
  if (!file.startsWith(WEB + path.sep)) { res.writeHead(403).end(); return; }
  fs.readFile(file, (err, data) => {
    if (err) { res.writeHead(404).end('nao encontrado'); return; }
    res.writeHead(200, { 'Content-Type': TYPES[path.extname(file)] || 'application/octet-stream' }).end(data);
  });
}).listen(PORT, '127.0.0.1', () => console.log(`DBLens em http://localhost:${PORT}`));
