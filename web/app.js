'use strict';
const NS = 'http://www.w3.org/2000/svg';
const CELL = 36, PADX = 8, H = 38, GAP = 20, VG = 86, MARGIN = 20;
const $ = id => document.getElementById(id);
const els = new Map();       // id do no -> <g>
let state = null, lastKey = null, busy = false;

const sleep = ms => new Promise(r => setTimeout(r, ms));
const speed = () => matchMedia('(prefers-reduced-motion: reduce)').matches ? 0 : 1;

async function api(cmd) {
  const r = await fetch('/api', { method: 'POST', body: JSON.stringify({ cmd }) });
  if (!r.ok) throw new Error('pedido recusado');
  return r.json();
}

function layout(root) {
  let cur = MARGIN, depth = 0;
  (function lay(n, d) {
    depth = Math.max(depth, d);
    n.w = Math.max(n.keys.length, 1) * CELL + PADX * 2;
    n.y = MARGIN + d * VG;
    if (!n.children.length) { n.x = cur; cur += n.w + GAP; }
    else {
      n.children.forEach(c => lay(c, d + 1));
      const a = n.children[0], b = n.children[n.children.length - 1];
      n.x = (a.x + a.w / 2 + b.x + b.w / 2) / 2 - n.w / 2;
    }
  })(root, 0);
  return { width: Math.max(cur - GAP + MARGIN, 400), height: MARGIN * 2 + depth * VG + H };
}

function keysMarkup(n, mark) {
  let s = `<rect class="shell" width="${n.w}" height="${H}" rx="11"/>`;
  n.keys.forEach((k, i) => {
    const cls = k === mark.last ? ' last' : '';
    s += `<g class="key${cls}" data-k="${k}" transform="translate(${PADX + i * CELL + 2},5)"><rect class="keyrect" width="${CELL - 4}" height="${H - 10}" rx="7"/><text x="${(CELL - 4) / 2}" y="${(H - 10) / 2 + 4.5}">${k}</text></g>`;
  });
  return s;
}

function render(st, mark = {}) {
  const root = st.root, { width, height } = layout(root);
  const svg = $('svg');
  svg.setAttribute('viewBox', `0 0 ${width} ${height}`);
  svg.style.maxHeight = Math.max(height, 200) * Math.min(1.6, 1100 / width) + 'px';
  const seen = new Set(); let edges = '';
  (function walk(n) {
    seen.add(n.id);
    let el = els.get(n.id);
    if (!el) {
      el = document.createElementNS(NS, 'g');
      el.setAttribute('class', 'node born');
      el.dataset.id = n.id;
      el.style.transform = `translate(${n.x}px,${n.y}px)`;
      $('nodes').appendChild(el); els.set(n.id, el);
      requestAnimationFrame(() => el.classList.remove('born'));
    }
    el.innerHTML = keysMarkup(n, mark);
    requestAnimationFrame(() => { el.style.transform = `translate(${n.x}px,${n.y}px)`; });
    n.children.forEach((c, i) => {
      const x1 = n.x + PADX + i * CELL + 2 - (i === 0 ? 0 : 0), y1 = n.y + H, x2 = c.x + c.w / 2, y2 = c.y;
      edges += `<path class="edge" data-p="${n.id}-${c.id}" d="M${x1} ${y1} C${x1} ${y1 + 34},${x2} ${y2 - 34},${x2} ${y2}"/>`;
      walk(c);
    });
  })(root);
  for (const [id, el] of els) if (!seen.has(id)) { el.remove(); els.delete(id); }
  $('edges').innerHTML = edges;
  $('s-count').textContent = st.count; $('s-height').textContent = st.height; $('s-splits').textContent = st.splits;
  state = st;
}

function log(t) { const d = document.createElement('div'); d.textContent = t; $('log').prepend(d); while ($('log').children.length > 6) $('log').lastChild.remove(); }
function say(t, err) { const m = $('msg'); m.textContent = t; m.className = 'msg' + (err ? ' err' : ''); }

async function hotPath(ids) {
  for (const id of ids) {
    const el = els.get(id); if (!el) continue;
    el.classList.add('hot');
    document.querySelectorAll(`.edge[data-p$="-${id}"]`).forEach(e => e.classList.add('hot'));
    await sleep(380 * speed());
  }
}
function clearHot() { document.querySelectorAll('.hot,.miss').forEach(e => e.classList.remove('hot', 'miss')); }

async function run(act, key) {
  if (busy) return; busy = true;
  try {
    const res = await api(`${act} ${key}`);
    $('s-visit').textContent = res.path.length;
    await hotPath(res.path);
    if (act === 'insert') {
      if (!res.ok) { say(`${key} já existe`, true); log(`insert ${key}: duplicada`); const el = els.get(res.path[res.path.length - 1]); if (el) el.classList.add('miss'); await sleep(500 * speed()); }
      else {
        lastKey = key; clearHot(); render(res.state, { last: key });
        const m = res.splits_delta ? `${key} inserida, ${res.splits_delta} split${res.splits_delta > 1 ? 's' : ''}` : `${key} inserida sem splits`;
        say(m); log(`insert ${key}: ${res.path.length} nós visitados, ${res.splits_delta} splits`);
        await sleep(350 * speed());
      }
    } else if (act === 'delete') {
      if (!res.ok) { say(`${key} não existe`, true); log(`delete ${key}: não existe`); els.get(res.path[res.path.length - 1])?.classList.add('miss'); await sleep(500 * speed()); }
      else { clearHot(); render(res.state, { last: null }); say(`${key} removida`); log(`delete ${key}: ${res.path.length} nós visitados`); await sleep(350 * speed()); }
    } else {
      const leaf = els.get(res.path[res.path.length - 1]);
      if (res.ok) { leaf?.querySelector(`.key[data-k="${key}"]`)?.classList.add('found'); say(`${key} encontrada em ${res.path.length} passos`); }
      else { leaf?.classList.add('miss'); say(`${key} não existe`, true); }
      log(`search ${key}: ${res.ok ? 'encontrada' : 'não existe'} (${res.path.length} nós)`);
      await sleep(700 * speed());
    }
    clearHot();
    if (act === 'search') render(state, { last: lastKey });
  } catch (e) { say('Sem ligação ao motor. O servidor está a correr?', true); $('engine').classList.remove('on'); }
  busy = false;
}

$('form').addEventListener('submit', e => { e.preventDefault(); submit('insert'); });
document.querySelector('[data-act="search"]').addEventListener('click', () => submit('search'));
document.querySelector('[data-act="delete"]').addEventListener('click', () => submit('delete'));
function submit(act) {
  const v = $('key').value.trim();
  if (!/^-?\d{1,9}$/.test(v)) { say('Escreve um número inteiro primeiro', true); return; }
  say(''); run(act, parseInt(v, 10)); $('key').value = ''; $('key').focus();
}
$('rand').addEventListener('click', async () => {
  if (busy) return;
  for (let i = 0; i < 10; i++) { await run('insert', 1 + Math.floor(Math.random() * 99)); await sleep(80); }
});
$('reset').addEventListener('click', async () => {
  if (busy) return; const r = await api('reset'); lastKey = null; clearHot(); render(r.state); say('Árvore limpa'); log('reset'); $('s-visit').textContent = 0;
});
api('reset').then(r => { $('engine').classList.add('on'); render(r.state); say('Insere uma chave para começar'); })
  .catch(() => say('Sem ligação ao motor. Corre "make run".', true));
