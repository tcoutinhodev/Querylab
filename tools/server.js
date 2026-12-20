// Servidor de desenvolvimento: serve web/ e liga o browser ao motor em C.
// POST /api {"cmd":"insert 5"} -> uma linha de JSON do build/querylab-repl
const http = require('http');
const fs = require('fs');
const path = require('path');
const { spawn, execFile } = require('child_process');
const readline = require('readline');

const ROOT = path.join(__dirname, '..');
const WEB = path.join(ROOT, 'web');
const PORT = Number(process.env.PORT) || 5173;
const TYPES = { '.html': 'text/html', '.css': 'text/css', '.js': 'text/javascript', '.svg': 'image/svg+xml' };

const engine = spawn(path.join(ROOT, 'build', 'querylab-repl'), [], { stdio: ['pipe', 'pipe', 'inherit'] });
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

const run = (cmd, args, opts = {}) => new Promise(resolve =>
  execFile(cmd, args, { cwd: ROOT, timeout: 60000, maxBuffer: 1 << 20, ...opts }, (err, stdout, stderr) =>
    resolve({ ok: !err, out: String(stdout || '') + String(stderr || '') })));

async function status() {
  const roadmap = await fs.promises.readFile(path.join(ROOT, 'ROADMAP.md'), 'utf8').catch(() => '');
  const log = (await run('git', ['log', '-n', '8', '--pretty=format:%h%x1f%s%x1f%cI'])).out;
  const commits = log ? log.split('\n').map(l => { const [hash, subject, date] = l.split('\x1f'); return { hash, subject, date }; }) : [];
  const total = Number((await run('git', ['rev-list', '--count', 'HEAD'])).out) || 0;
  const files = (await run('git', ['ls-files'])).out.split('\n').filter(f => /^(engine|web|tools)\//.test(f));
  const loc = {};
  for (const f of files) {
    const ext = path.extname(f).slice(1) || 'outro';
    const txt = await fs.promises.readFile(path.join(ROOT, f), 'utf8').catch(() => '');
    loc[ext] = (loc[ext] || 0) + (txt ? txt.split('\n').length : 0);
  }
  return { roadmap, commits, commitCount: total, files: files.length, loc };
}

const ALLOWED = /^(insert|delete|search) -?\d{1,9}$|^reset$|^(parse|plan) [^\r\n]{1,400}$|^index (add|drop) [a-z_]{1,30}\.[a-z_]{1,30}$|^catalog$/;

http.createServer((req, res) => {
  if (req.method === 'GET' && req.url === '/api/status') {
    status().then(d => res.writeHead(200, { 'Content-Type': 'application/json' }).end(JSON.stringify(d)));
    return;
  }
  if (req.method === 'POST' && req.url === '/api/tests') {
    run('make', ['test']).then(r => res.writeHead(200, { 'Content-Type': 'application/json' }).end(JSON.stringify({ ...r, at: new Date().toISOString() })));
    return;
  }
  if (req.method === 'POST' && req.url === '/api') {
    let body = '';
    req.on('data', d => { body += d; if (body.length > 800) req.destroy(); });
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
}).listen(PORT, '127.0.0.1', () => console.log(`Querylab em http://localhost:${PORT}`));
