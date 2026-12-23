// Screens of the graphic and parametric equalizers and the AutoEQ search.
import { call, clamp, confirm, dsp, h, icon, iconButton, openPage, prompt, round, t, toast } from './core.js';
import { Surface, bandDb, nodesCurve } from './surfaces.js';

const trimmed = (v, d) => String(round(v, d));
export const parseGeq = (s) => s.replace('GraphicEQ:', '').replace(/\n/g, ' ').split(';').map((p) => p.trim().split(/\s+/).map(Number)).filter((p) => p.length >= 2 && Number.isFinite(p[0]) && Number.isFinite(p[1])).map(([freq, gain]) => ({ freq, gain }));
export const formatGeq = (nodes) => `GraphicEQ: ${nodes.map((n) => `${trimmed(n.freq, 2)} ${trimmed(n.gain, 6)}; `).join('')}`;
const TYPES = ['peq_filter_type_peaking', 'peq_filter_type_low_shelf', 'peq_filter_type_high_shelf'], APO = ['PK', 'LSC', 'HSC'];
export const parsePeq = (s) => s.replace('PEQ:', '').replace(/\n/g, ' ').split(';').map((p) => p.trim().split(/\s+/).map(Number)).filter((p) => p.length >= 4 && p.every(Number.isFinite) && p[0] > 0 && p[2] > 0).map(([freq, gain, q, type]) => ({ freq, gain, q, type }));
export const formatPeq = (bands) => `PEQ: ${bands.map((b) => `${trimmed(b.freq, 2)} ${trimmed(b.gain, 6)} ${trimmed(b.q, 4)} ${b.type}; `).join('')}`;
const toApo = (bands, preamp) => `Preamp: ${trimmed(preamp, 6)} dB\n${bands.map((b, i) => `Filter ${i + 1}: ON ${APO[b.type]} Fc ${trimmed(b.freq, 2)} Hz Gain ${trimmed(b.gain, 6)} dB Q ${trimmed(b.q, 4)}\n`).join('')}`;
export function fromApo(text) {
  const bands = [];
  let preamp = 0, skipped = 0;
  for (const line of text.split(/\r?\n/)) {
    const p = /^\s*Preamp:\s*([-\d.]+)\s*dB/i.exec(line), f = /Filter\s*\d*:\s+ON\s+(\S+)\s+Fc\s+([\d.]+)\s+Hz\s+Gain\s+([-\d.]+)\s+dB(?:\s+Q\s+([\d.]+))?/i.exec(line);
    if (p) preamp = clamp(Number(p[1]) || 0, -30, 0);
    if (f) {
      const type = { PK: 0, PEQ: 0, MODAL: 0, LSC: 1, LS: 1, LSQ: 1, HSC: 2, HS: 2, HSQ: 2 }[f[1].toUpperCase()], b = { freq: +f[2], gain: +f[3], q: f[4] ? +f[4] : 0.7071, type };
      if (type === undefined || !(b.freq > 0) || !(b.q > 0) || !Number.isFinite(b.gain)) skipped++; else bands.push(b);
    } else if (/^\s*Filter\s*\d*:\s+ON\b/i.test(line)) skipped++;
  }
  return { bands, preamp, skipped };
}

// Range of the axis that shows every point, in steps of the grid.
function range(values, least) {
  const top = Math.max(least, Math.ceil((Math.max(0, ...values) + 1) / 3) * 3), low = Math.min(-least, Math.floor((Math.min(0, ...values) - 1) / 3) * 3);
  return { min: low, max: top, grid: top - low > 48 ? 6 : 3 };
}
export function geqSurface(height) {
  const s = new Surface({ height, digits: 1, low: 20, high: 24000 });
  s.show = (nodes) => {
    const sorted = [...nodes].sort((a, b) => a.freq - b.freq), f = sorted.map((n) => n.freq), g = sorted.map((n) => n.gain);
    Object.assign(s, range(g, 15));
    s.quick = nodesCurve;
    s.set(nodes.length ? g : [0, 0, 0, 0, 0, 0], nodes.length ? f : [30, 100, 300, 1000, 3000, 10000]);
    if (!nodes.length) { s.response = s.at.map(() => 0); s.draw(); }
  };
  return s;
}
export function peqSurface(height) {
  const s = new Surface({ height, digits: 1, low: 20, high: 20000 });
  s.show = (bands, preamp) => {
    s.quick = (_, __, at) => at.map((f) => preamp + bands.reduce((sum, b) => sum + bandDb(b, f), 0));
    const curve = s.quick(null, null, s.at), sorted = [...bands].sort((a, b) => a.freq - b.freq);
    Object.assign(s, range(curve, 15));
    s.set(sorted.length ? sorted.map((b) => b.gain) : [0, 0, 0, 0, 0, 0], sorted.length ? sorted.map((b) => b.freq) : [30, 100, 300, 1000, 3000, 10000]);
  };
  return s;
}

// A number with - and + buttons. scale: how much one press changes.
function numberField(label, value, { min, max, scale, digits, error, unit }, onchange) {
  const input = h('input', { inputmode: 'decimal', spellcheck: false, 'aria-label': label });
  input.value = trimmed(value, digits);
  const small = h('small');
  const read = () => { const s = input.value.trim().replace(',', '.'), v = Number(s); return s !== '' && Number.isFinite(v) && v >= min && v <= max ? v : null; };
  const check = () => { const v = read(); box.classList.toggle('bad', v === null); small.textContent = v === null ? error : ''; if (v !== null) onchange(v); };
  const step = (d) => { const v = read() ?? value; input.value = trimmed(clamp(scale(v, d), min, max), digits); check(); };
  input.addEventListener('input', check);
  input.addEventListener('keydown', (e) => { const d = { ArrowUp: 1, ArrowDown: -1 }[e.key]; if (d) { e.preventDefault(); step(d); } });
  input.addEventListener('wheel', (e) => { if (document.activeElement === input) { e.preventDefault(); step(-Math.sign(e.deltaY)); } }, { passive: false });
  const box = h('div', { class: 'field' }, h('span', {}, `${label}${unit ? ` (${unit})` : ''}`), h('div', { class: 'stepper' }, iconButton('remove', t('number_box_decrement'), () => step(-1)), input, iconButton('add', t('number_box_increment'), () => step(1))), small);
  box.valid = () => read() !== null;
  return box;
}
const byFrequency = (v, d) => Math.round(v * (d > 0 ? 1.03 : 1 / 1.03) + (v < 40 ? d : 0));
const bySteps = (step) => (v, d) => v + d * step;

// Both editors work the same way: a list, an editor of one item, a preview.
function editorPage({ title, items, draw, surface, item, fields, fresh, save, chips, texts, extra }) {
  let editing = null, copy = null;
  const box = h('div', { class: 'card' }), preview = h('div', { class: 'card' }, h('div', { class: 'head quiet', style: { color: 'var(--on-surface)' } }, h('span', {}, t(texts.preview))), surface.canvas);
  const store = () => { items.sort((a, b) => a.freq - b.freq); save(); };
  const refresh = () => { draw(); if (!editing) list(); };
  const list = () => {
    box.replaceChildren(h('div', { class: 'head quiet', style: { color: 'var(--on-surface)' } }, h('span', {}, t(texts.list))),
      items.length ? h('div', { class: 'nodes' }, items.map((n) => h('div', { class: 'node', role: 'button', tabindex: '0', onclick: () => edit(n), onkeydown: (e) => { if (e.key === 'Enter' && e.target === e.currentTarget) edit(n); } }, item(n), iconButton('delete', t(texts.remove), (e) => { e.stopPropagation(); items.splice(items.indexOf(n), 1); store(); refresh(); })))) : h('div', { class: 'empty' }, t(texts.empty)));
  };
  let inputs = [];
  const edit = (n) => {
    editing = n;
    copy = { ...n };
    inputs = fields(n, () => { draw(); });
    const at = items.indexOf(n), go = (d) => { if (finish()) edit(items[clamp(items.indexOf(n) + d, 0, items.length - 1)]); };
    box.replaceChildren(h('div', { class: 'head quiet', style: { color: 'var(--on-surface)' } }, h('span', {}, t(texts.editor)), h('span', { style: { display: 'flex', flex: 'none' } }, iconButton('keyboard_arrow_up', t('geq_previous_node'), () => go(-1)), iconButton('keyboard_arrow_down', t('geq_next_node'), () => go(1)))),
      h('div', { style: { padding: '0 18px 8px' } }, inputs), h('div', { style: { display: 'flex', 'justify-content': 'end', gap: '8px', padding: '0 12px 12px' } },
        h('button', { class: 'text-button', onclick: () => { if (n.isNew) items.splice(items.indexOf(n), 1); else Object.assign(n, copy); delete n.isNew; editing = null; refresh(); } }, t(texts.cancel)),
        h('button', { class: 'text-button', onclick: () => { if (finish()) refresh(); } }, t(texts.done))));
    if (at < 0) draw();
    inputs[0].querySelector('input')?.select();
  };
  const finish = () => { if (inputs.some((i) => i.valid && !i.valid())) return false; delete editing.isNew; editing = null; store(); draw(); return true; };
  const add = () => { if (editing && !finish()) return; const n = { ...fresh(), isNew: true }; items.push(n); items.sort((a, b) => a.freq - b.freq); edit(n); draw(); };
  const page = openPage(title, [h('div', { class: 'chips' }, chips({ add, refresh: () => { editing = null; store(); refresh(); } }).map(([text, symbol, run]) => h('button', { class: 'chip', onclick: run }, icon(symbol), text))), h('div', { class: 'split' }, h('div', {}, extra, box), preview)], {
    ask: async () => {
      if (!editing || finish()) return true;
      const leave = await confirm(t(texts.leaveTitle), t(texts.leave));
      if (leave) { if (editing.isNew) items.splice(items.indexOf(editing), 1); else Object.assign(editing, copy); store(); }
      return leave;
    },
  });
  refresh();
  return page;
}

export function openGraphic() {
  const nodes = parseGeq(dsp.get('geq_nodes')), surface = geqSurface(340);
  const replace = (fresh) => { nodes.splice(0, nodes.length, ...fresh); };
  editorPage({
    title: t('title_activity_geq'), items: nodes, surface, draw: () => surface.show(nodes), save: () => dsp.set('geq_nodes', formatGeq(nodes)),
    item: (n) => [h('span', { class: 'f' }, `${trimmed(n.freq, 2)}Hz`), h('span', { class: 'grow' }, `${n.gain.toFixed(2)}dB`)],
    fresh: () => ({ freq: 1000, gain: 0 }),
    fields: (n, changed) => [
      numberField(t('geq_frequency'), n.freq, { min: 1, max: 24000, scale: byFrequency, digits: 2, error: t('geq_frequeny_range'), unit: 'Hz' }, (v) => { n.freq = v; changed(); }),
      numberField(t('geq_gain'), n.gain, { min: -32, max: 32, scale: bySteps(0.5), digits: 3, error: t('geq_gain_range'), unit: 'dB' }, (v) => { n.gain = v; changed(); }),
    ],
    chips: ({ add, refresh }) => [
      [t('gep_add_node'), 'add', add],
      [t('geq_reset'), 'history', async () => { if (await confirm(t('geq_reset_confirm_title'), t('geq_reset_confirm'))) { replace([]); refresh(); } }],
      [t('geq_autoeq'), 'search', async () => { const s = await openAutoEq(); if (s) { replace(parseGeq(s)); refresh(); } }],
      [t('geq_edit_as_string'), 'edit', async () => { const s = await prompt(t('geq_edit_as_string'), formatGeq(nodes), { hint: t('geq_edit_hint'), multiline: true }); if (s !== undefined) { replace(parseGeq(s)); refresh(); } }],
    ],
    texts: { preview: 'geq_preview', list: 'geq_node_list', editor: 'geq_node_editor', empty: 'geq_no_nodes_defined', remove: 'geq_delete_node', cancel: 'geq_cancel', done: 'geq_done', leaveTitle: 'geq_discard_changes_title', leave: 'geq_discard_changes' },
  });
}

export function openParametric() {
  const bands = parsePeq(dsp.get('peq_bands')), surface = peqSurface(340);
  const replace = (r) => { bands.splice(0, bands.length, ...r.bands); dsp.set('peq_preamp', r.preamp); };
  const preamp = h('div', { class: 'card', style: { padding: '4px 18px' } });
  editorPage({
    title: t('title_activity_peq'), items: bands, extra: preamp, surface, draw: () => surface.show(bands, dsp.num('peq_preamp')), save: () => dsp.set('peq_bands', formatPeq(bands)),
    item: (b) => [h('span', { class: 'f' }, `${trimmed(b.freq, 2)}Hz`), h('span', { class: 'f' }, `${b.gain.toFixed(2)}dB`), h('span', { class: 'f' }, `Q ${trimmed(b.q, 3)}`), h('span', { class: 'grow summary' }, t(TYPES[b.type]))],
    fresh: () => ({ freq: 1000, gain: 0, q: 1.41, type: 0 }),
    fields: (b, changed) => {
      const kinds = h('div', { class: 'field' }, h('span', {}, t('peq_filter_type')), h('div', { style: { display: 'flex', gap: '8px', 'flex-wrap': 'wrap' }, role: 'radiogroup' }, TYPES.map((name, i) => h('button', { class: `chip round${b.type === i ? ' on' : ''}`, role: 'radio', 'aria-checked': String(b.type === i), onclick: (e) => { b.type = i; for (const c of e.currentTarget.parentNode.children) { c.classList.toggle('on', c === e.currentTarget); c.setAttribute('aria-checked', c === e.currentTarget); } changed(); } }, t(name)))));
      return [
        numberField(t('peq_frequency'), b.freq, { min: 20, max: 20000, scale: byFrequency, digits: 2, error: t('peq_frequency_range'), unit: 'Hz' }, (v) => { b.freq = v; changed(); }),
        numberField(t('peq_gain'), b.gain, { min: -30, max: 30, scale: bySteps(0.5), digits: 3, error: t('peq_gain_range'), unit: 'dB' }, (v) => { b.gain = v; changed(); }),
        numberField(t('peq_q_factor'), b.q, { min: 0.1, max: 30, scale: bySteps(0.1), digits: 4, error: t('peq_q_range') }, (v) => { b.q = v; changed(); }), kinds];
    },
    chips: ({ add, refresh }) => [
      [t('peq_add_band'), 'add', add],
      [t('peq_import'), 'download', async () => {
        try {
          const f = await call('file.open', { extensions: ['.txt'] });
          if (!f) return;
          const r = fromApo(new TextDecoder().decode(Uint8Array.from(atob(f.base64), (c) => c.charCodeAt(0))));
          if (!r.bands.length) return toast(t('peq_import_error'));
          replace(r); refresh();
          toast(t('peq_import_success', r.bands.length) + (r.skipped ? `\n${t('win_filters_skipped', r.skipped)}` : ''));
        } catch (e) { toast(e.message); }
      }],
      [t('peq_export'), 'launch', async () => { try { if (await call('file.save', { name: 'JamesDSP PEQ.txt', extensions: ['.txt'], text: toApo(bands, dsp.num('peq_preamp')) })) toast(t('peq_export_success')); } catch (e) { toast(e.message); } }],
      [t('peq_edit_as_string'), 'edit', async () => {
        const s = await prompt(t('peq_edit_as_string'), toApo(bands, dsp.num('peq_preamp')), { hint: t('peq_edit_hint'), multiline: true, check: (v) => (!v || fromApo(v).bands.length || /preamp/i.test(v) ? '' : t('peq_import_error')) });
        if (s !== undefined) { replace(fromApo(s)); refresh(); }
      }],
      [t('peq_reset'), 'history', async () => { if (await confirm(t('peq_reset_confirm_title'), t('peq_reset_confirm'))) { replace({ bands: [], preamp: 0 }); refresh(); } }],
    ],
    texts: { preview: 'peq_preview', list: 'peq_band_list', editor: 'peq_band_editor', empty: 'peq_no_bands_defined', remove: 'peq_delete_band', cancel: 'peq_cancel', done: 'peq_done', leaveTitle: 'peq_discard_changes_title', leave: 'peq_discard_changes' },
  });
  const field = () => numberField(t('peq_preamp'), dsp.num('peq_preamp'), { min: -30, max: 0, scale: bySteps(0.5), digits: 3, error: t('peq_preamp_range'), unit: 'dB' }, (v) => dsp.set('peq_preamp', v));
  dsp.bind(preamp, ['peq_preamp'], () => { if (!preamp.contains(document.activeElement)) preamp.replaceChildren(field()); surface.show(bands, dsp.num('peq_preamp')); });
}

// --------------------------------------------------------------- AutoEQ
const SOURCE = 'https://raw.githubusercontent.com/jaakkopasanen/AutoEq/master/results/';
let catalogue;
async function readCatalogue() {
  const answer = await fetch(`${SOURCE}INDEX.md`);
  if (!answer.ok) throw new Error(`HTTP ${answer.status}`);
  return (await answer.text()).split('\n').map((l) => /^- \[(.+?)\]\(\.\/(.+)\) by (.+)$/.exec(l)).filter(Boolean).map((m) => ({ name: m[1], path: m[2], by: m[3], key: m[1].toLowerCase() }));
}
function openAutoEq() {
  return new Promise((done) => {
    let result, asked = 0;
    const input = h('input', { type: 'search', placeholder: t('autoeq_enter_model'), 'aria-label': t('autoeq_enter_model'), autofocus: true, spellcheck: false }), results = h('div', { class: 'card' });
    const message = (s) => results.replaceChildren(h('div', { class: 'empty' }, s));
    message(t('win_autoeq_source'));
    const search = async () => {
      const mine = ++asked, words = input.value.toLowerCase().split(/\s+/).filter(Boolean);
      if (words.join('').length < 2) return message(t('win_autoeq_source'));
      if (!catalogue) message(t('preparing'));
      try { catalogue ||= readCatalogue(); await catalogue; } catch (e) { catalogue = null; return message(`${t('win_no_network')}\n${e.message}`); }
      if (mine !== asked) return;
      const found = (await catalogue).filter((p) => words.every((w) => p.key.includes(w))), shown = found.slice(0, 100);
      if (!shown.length) return message(t('autoeq_no_results'));
      results.replaceChildren(found.length > shown.length ? h('div', { class: 'empty', style: { padding: '14px 18px' } }, t('autoeq_partial_results_warning', shown.length)) : '',
        ...shown.map((p) => h('button', { class: 'row', onclick: async () => {
          try {
            const answer = await fetch(`${SOURCE}${p.path}/${encodeURIComponent(`${decodeURIComponent(p.path.split('/').pop())} GraphicEQ.txt`)}`);
            const text = answer.ok ? await answer.text() : '';
            if (!parseGeq(text).length) throw new Error(`HTTP ${answer.status}`);
            result = text;
            page.close();
          } catch (e) { toast(`${t('win_no_network')}\n${e.message}`); }
        } }, h('div', { class: 'text' }, h('div', { class: 'title' }, p.name), h('div', { class: 'summary' }, p.by)))));
    };
    let timer;
    input.addEventListener('input', () => { clearTimeout(timer); timer = setTimeout(search, 250); });
    const page = openPage(t('autoeq_search'), [h('div', { class: 'search', style: { background: 'var(--background)', padding: '4px 0 14px' } }, input), results], { onclose: () => done(result) });
    input.focus();
  });
}
