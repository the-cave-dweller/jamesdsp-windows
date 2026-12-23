// What every screen uses: DOM helper, host bridge, texts, settings, widgets.
import { ICONS, LANGUAGES } from './generated.js';

// ------------------------------------------------------------------- DOM
export function h(tag, props, ...children) {
  const node = document.createElement(tag);
  for (const [k, v] of Object.entries(props || {})) {
    if (v === undefined || v === null || v === false) continue;
    if (k.startsWith('on')) node.addEventListener(k.slice(2), v);
    else if (k === 'class') node.className = v;
    else if (k === 'style' && typeof v === 'object') for (const [a, b] of Object.entries(v)) node.style.setProperty(a, b);
    else if (k in node && typeof v !== 'string') node[k] = v;
    else node.setAttribute(k, v === true ? '' : v);
  }
  node.append(...children.flat(3).filter((c) => c !== null && c !== undefined && c !== false));
  return node;
}

const MORE_ICONS = { // Material Icons (Apache 2.0) that Android gets from its library
  arrow_back: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M20 11H7.83l5.59-5.59L12 4l-8 8 8 8 1.41-1.41L7.83 13H20v-2z"/></svg>',
  more_vert: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M12 8c1.1 0 2-.9 2-2s-.9-2-2-2-2 .9-2 2 .9 2 2 2zm0 2c-1.1 0-2 .9-2 2s.9 2 2 2 2-.9 2-2-.9-2-2-2zm0 6c-1.1 0-2 .9-2 2s.9 2 2 2 2-.9 2-2-.9-2-2-2z"/></svg>',
};
export function icon(name) {
  const holder = document.createElement('template');
  holder.innerHTML = MORE_ICONS[name] || ICONS[name] || '<svg viewBox="0 0 24 24"></svg>'; // our own drawings
  return holder.content.firstChild;
}

export const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
export const round = (v, digits) => Number(v.toFixed(digits));

// ---------------------------------------------------------------- bridge
const listeners = {};
let next = 1;
const waiting = new Map();
let send;

function receive(message) {
  if (message.id) {
    const w = waiting.get(message.id);
    waiting.delete(message.id);
    if (!w) return;
    if (message.error) w[1](new Error(message.error));
    else w[0](message.result);
  } else {
    for (const f of listeners[message.event] || []) f(message.data);
  }
}

export async function connect() {
  if (window.chrome?.webview) {
    window.chrome.webview.addEventListener('message', (e) => receive(e.data));
    send = (m) => window.chrome.webview.postMessage(m);
  } else {
    send = (await import('./mock.js')).start(receive); // a browser, for development
  }
}
export function call(method, params = {}) {
  return new Promise((ok, bad) => {
    const id = next++;
    waiting.set(id, [ok, bad]);
    send({ id, method, params });
  });
}
export function on(event, f) {
  (listeners[event] ||= []).push(f);
  return () => { listeners[event] = listeners[event].filter((x) => x !== f); };
}

// ----------------------------------------------------------------- texts
let words = {}, english = {};
export let language = 'en';
const RTL = ['ar', 'fa', 'he'];

export async function loadLanguage(choice, system) {
  const wanted = (choice && choice !== 'system' ? choice : system) || 'en';
  const base = wanted.split('-')[0];
  const alias = { no: 'nb', iw: 'he', in: 'id' }[base] || base;
  const chinese = /^zh-(TW|HK|MO|Hant)/i.test(wanted) ? 'zh-TW' : 'zh-CN';
  language = [wanted, alias === 'zh' ? chinese : alias, `${alias}-${alias.toUpperCase()}`].find((l) => LANGUAGES.includes(l)) || 'en';
  const get = (l) => fetch(`lang/${l}.json`).then((r) => r.json());
  english = await get('en');
  words = language === 'en' ? english : await get(language);
  document.documentElement.lang = language;
  document.documentElement.dir = RTL.includes(language) ? 'rtl' : 'ltr';
}
export function t(key, ...args) {
  let i = 0;
  const s = words[key] ?? english[key] ?? key;
  return args.length ? s.replace(/%(?:(\d)\$)?[sd]/g, (_, n) => args[n ? n - 1 : i++]) : s;
}

// -------------------------------------------------------------- settings
// Sound settings use the keys and formats of the mobile app.
export const DEFAULTS = {
  powered_on: 'true',
  limiter_threshold: '-0.1', limiter_release: '60', output_postgain: '0',
  compander_enable: 'false', compander_timeconstant: '0.22', compander_granularity: '0', compander_tftransforms: '0',
  compander_response: '95.0;200.0;400.0;800.0;1600.0;3400.0;7500.0;0;0;0;0;0;0;0',
  bass_enable: 'false', bass_max_gain: '5',
  eq_enable: 'false', eq_filter_type: '0', eq_interpolation: '0',
  eq_bands: '25.0;40.0;63.0;100.0;160.0;250.0;400.0;630.0;1000.0;1600.0;2500.0;4000.0;6300.0;10000.0;16000.0;0;0;0;0;0;0;0;0;0;0;0;0;0;0;0',
  peq_enable: 'false', peq_bands: 'PEQ: ', peq_preamp: '0',
  geq_enable: 'false', geq_nodes: 'GraphicEQ: ',
  ddc_enable: 'false', ddc_file: '',
  convolver_enable: 'false', convolver_file: '', convolver_sample_rate_files: '{}', convolver_mode: '0', convolver_adv_imp: '-80;-100;0;0;0;0',
  liveprog_enable: 'false', liveprog_file: '',
  tube_enable: 'false', tube_drive: '2', stereowide_enable: 'false', stereowide_mode: '60',
  bs2b_crossfeed_enable: 'false', bs2b_crossfeed_mode: '5', reverb_enable: 'false', reverb_preset: '15',
};

class Store {
  constructor(method, defaults) { this.method = method; this.defaults = defaults; this.values = {}; this.watchers = new Set(); this.pending = null; }
  load(values) {
    const before = this.values;
    this.values = { ...values };
    for (const w of this.watchers) if (w.keys.some((k) => before[k] !== this.values[k])) w.f();
  }
  get(k) { return this.values[k] ?? this.defaults[k] ?? ''; }
  num(k) { const v = parseFloat(this.get(k)); return Number.isFinite(v) ? v : parseFloat(this.defaults[k]) || 0; }
  bool(k) { return this.get(k) === 'true'; }
  set(k, v) { this.setAll({ [k]: String(v) }); }
  setAll(values) {
    const changed = Object.keys(values).filter((k) => this.values[k] !== values[k]);
    if (!changed.length) return;
    for (const k of changed) this.values[k] = values[k];
    if (!this.pending) {
      this.pending = {};
      // A slider moves faster than the sound needs to follow.
      setTimeout(() => { const p = this.pending; this.pending = null; call(this.method, { values: p }).catch((e) => toast(e.message)); }, 25);
    }
    for (const k of changed) this.pending[k] = values[k];
    for (const w of this.watchers) if (w.keys.some((k) => changed.includes(k))) w.f();
  }
  // Calls f now and whenever one of the keys changes, while the node lives.
  bind(node, keys, f) {
    const w = { keys, f: () => { if (node.isConnected || !w.seen) f(); else this.watchers.delete(w); if (node.isConnected) w.seen = true; } };
    this.watchers.add(w);
    f();
    return node;
  }
}
export const dsp = new Store('settings.set', DEFAULTS);
export const app = new Store('app.set', {
  theme: 'default', theme_mode: 'system', pure_black: 'false', show_icons: 'false', language: 'system', mode: '',
  capture_source: '', capture_output: '', capture_delay: '20', capture_switch_default: 'true', capture_suspend: 'true',
  profiles: 'false', start_with_windows: 'false', start_hidden: 'true', close_to_tray: 'true', editor_size: '13',
});
export const state = { audio: null, info: {} }; // last word of the host

// --------------------------------------------------------------- widgets
const layers = () => document.getElementById('layers');
const closers = []; // Esc and Back close the last thing that was opened

function layer(node, close) {
  const before = document.activeElement;
  const entry = { close: (v) => { const i = closers.indexOf(entry); if (i < 0) return; closers.splice(i, 1); node.remove(); before?.focus?.({ preventScroll: true }); close?.(v); } };
  closers.push(entry);
  return entry;
}
export function goBack() {
  const last = closers.at(-1);
  if (!last) return false;
  (last.ask || last.close)();
  return true;
}
window.addEventListener('keydown', (e) => {
  if (e.key === 'Escape' || (e.altKey && e.key === 'ArrowLeft')) { if (goBack()) e.preventDefault(); }
});
window.addEventListener('mouseup', (e) => { if (e.button === 3) { e.preventDefault(); goBack(); } });

export function toast(text, action, run) {
  const node = h('div', { class: 'toast' }, h('span', {}, text), action && h('button', { onclick: () => { node.remove(); run(); } }, action));
  const box = document.getElementById('toasts');
  while (box.children.length > 2) box.firstChild.remove();
  box.append(node);
  setTimeout(() => node.remove(), action ? 8000 : Math.max(3500, text.length * 60));
}

// buttons: [text, value or function, class]. A function returning false keeps
// the dialog open. Resolves with the value, undefined when dismissed.
export function dialog({ title, body, buttons = [], wide = false, onclose, label }) {
  return new Promise((done) => {
    const inside = h('div', { class: wide ? 'inside wide' : 'inside' }, body);
    const box = h('div', { class: 'dialog', role: 'dialog', 'aria-modal': 'true', 'aria-label': title || label || '' },
      title && h('h2', {}, title), inside,
      buttons.length > 0 && h('div', { class: 'buttons' }, buttons.map(([text, value, style]) => h('button', {
        class: `text-button ${style || ''}`,
        onclick: async () => { const v = typeof value === 'function' ? await value() : value; if (v !== false) entry.close(v === undefined ? true : v); },
      }, text))));
    const scrim = h('div', { class: 'scrim', onpointerdown: (e) => { if (e.target === scrim) entry.close(); } }, box);
    const entry = layer(scrim, (v) => { onclose?.(v); done(v); });
    box.closeDialog = entry.close;
    layers().append(scrim);
    trapFocus(box);
    (box.querySelector('[autofocus]') || box.querySelector('[aria-checked=true]') || box.querySelector('input, button'))?.focus({ preventScroll: true });
    box.querySelector('[aria-checked=true]')?.scrollIntoView({ block: 'center' });
  });
}
function trapFocus(box) {
  box.addEventListener('keydown', (e) => {
    if (e.key !== 'Tab') return;
    const all = [...box.querySelectorAll('button, input, textarea, canvas[tabindex]')].filter((n) => !n.disabled && n.offsetParent);
    const edge = e.shiftKey ? all[0] : all.at(-1);
    if (document.activeElement === edge) { e.preventDefault(); (e.shiftKey ? all.at(-1) : all[0])?.focus(); }
  });
}
export const closeDialog = (inner) => inner.closest('.dialog').closeDialog();
export const confirm = (title, text, yes = t('yes'), no = t('no')) => dialog({ title, body: text, buttons: [[no, () => null], [yes, true]] }).then((v) => v === true);
export const inform = (title, text) => dialog({ title, body: text, buttons: [[t('close'), true]] });

export function prompt(title, value, { hint, check, multiline, ok = t('win_ok'), select } = {}) {
  let result;
  const input = h(multiline ? 'textarea' : 'input', { autofocus: true, spellcheck: false, rows: multiline ? 8 : undefined, 'aria-label': hint || title });
  input.value = value;
  const error = h('small');
  const field = h('label', { class: 'field' }, hint && h('span', {}, hint), input, error);
  const accept = () => {
    const problem = check?.(input.value.trim());
    field.classList.toggle('bad', !!problem);
    error.textContent = problem || '';
    if (problem) return false;
    result = input.value.trim();
    return true;
  };
  input.addEventListener('keydown', (e) => { if (e.key === 'Enter' && !multiline && accept()) closeDialog(input); });
  const shown = dialog({ title, body: field, buttons: [[t('win_cancel'), () => null], [ok, accept]] });
  if (select) input.setSelectionRange(0, select); else input.select();
  return shown.then(() => result);
}

export function menu(anchor, items) {
  const box = h('div', { class: 'menu', role: 'menu' }, items.filter(Boolean).map(([text, run, symbol]) =>
    h('button', { role: 'menuitem', onclick: () => { entry.close(); run(); } }, symbol && icon(symbol), text)));
  const shade = h('div', { style: { position: 'fixed', inset: '0', 'z-index': '29' }, onpointerdown: (e) => { if (e.target === shade) { e.preventDefault(); entry.close(); } }, oncontextmenu: (e) => e.preventDefault() }, box);
  const entry = layer(shade);
  layers().append(shade);
  const a = anchor instanceof Element ? anchor.getBoundingClientRect() : { left: anchor.clientX, right: anchor.clientX, top: anchor.clientY, bottom: anchor.clientY };
  const { offsetWidth: w, offsetHeight: hh } = box;
  box.style.left = `${clamp(a.right - w > 8 && a.left > innerWidth / 2 ? a.right - w : a.left, 8, innerWidth - w - 8)}px`;
  box.style.top = `${a.bottom + hh + 8 < innerHeight ? a.bottom : Math.max(8, a.top - hh)}px`;
  box.addEventListener('keydown', (e) => {
    const d = { ArrowDown: 1, ArrowUp: -1 }[e.key];
    if (!d) return;
    e.preventDefault();
    const all = [...box.children];
    all[(all.indexOf(document.activeElement) + d + all.length) % all.length].focus();
  });
  box.firstChild?.focus();
}

export const iconButton = (name, label, onclick) => h('button', { class: 'icon-button', title: label, 'aria-label': label, onclick }, icon(name));

export function lift(content, bar) {
  content.addEventListener('scroll', () => bar.classList.toggle('lifted', content.scrollTop > 4), { passive: true });
}

// A full screen over the main one. ask() may refuse to leave (false).
export function openPage(title, body, { actions = [], ask, fab, onclose, fill } = {}) {
  const heading = h('h1', {}, title);
  const back = h('button', { class: 'icon-button', title: t('win_back'), 'aria-label': t('win_back'), onclick: () => entry.ask() }, icon('arrow_back'));
  const bar = h('header', { class: 'topbar' }, h('div', { class: 'start' }, back), heading, h('div', { class: 'end' }, actions));
  const content = fill ? body : h('div', { class: 'content' }, body);
  const node = h('section', { class: 'frame page', tabindex: '-1' }, bar, content, fab);
  const entry = layer(node, onclose);
  entry.ask = async () => { if (!ask || (await ask()) !== false) entry.close(); };
  if (!fill) lift(content, bar);
  document.getElementById('pages').append(node);
  node.focus({ preventScroll: true });
  return { close: entry.close, node, setTitle: (s) => { heading.textContent = s; } };
}

// ------------------------------------------------- rows bound to settings
export function row({ title, summary, onclick, symbol, end, role, checked, disabled }) {
  const s = h('div', { class: 'summary' }, summary);
  if (!summary) s.hidden = true;
  const node = h(onclick ? 'button' : 'div', { class: `row${disabled ? ' disabled' : ''}`, onclick, role, 'aria-checked': checked === undefined ? undefined : String(checked) },
    symbol && icon(symbol), h('div', { class: 'text' }, h('div', { class: 'title' }, title), s), end);
  node.setSummary = (text) => { s.textContent = text || ''; s.hidden = !text; };
  return node;
}

export function switchRow(store, key, { title, summary, symbol, onchange }) {
  const node = row({ title, summary: typeof summary === 'string' ? summary : ' ', symbol, role: 'switch', checked: false, end: h('span', { class: 'switch' }),
    onclick: async () => { const v = !store.bool(key); if (!onchange || (await onchange(v)) !== false) store.set(key, v); } });
  return store.bind(node, [key], () => {
    node.setAttribute('aria-checked', store.bool(key));
    if (summary && typeof summary !== 'string') node.setSummary(summary[store.bool(key) ? 1 : 0]);
    else if (!summary) node.setSummary('');
  });
}

export function sliderRow(store, key, { title, min, max, unit = '', digits = 2, step }) {
  step ||= 10 ** -digits;
  const show = (v) => `${v.toFixed(digits)}${unit}`;
  const range = h('input', { type: 'range', min: String(min), max: String(max), step: 'any', 'aria-label': title });
  const value = h('button', { class: 'value', title: t('slider_dialog_title') });
  const snap = (v) => clamp(round(Math.round(v / step) * step, digits), min, max);
  range.addEventListener('input', () => store.set(key, snap(+range.value)));
  // Arrow keys and the wheel move by a hundredth of the range, at least one step.
  const stride = Math.max(step, Math.round((max - min) / 100 / step) * step);
  const nudge = (d) => store.set(key, snap(store.num(key) + d * stride));
  range.addEventListener('keydown', (e) => {
    const d = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1, PageUp: 10, PageDown: -10 }[e.key];
    if (d) { e.preventDefault(); nudge(d); }
  });
  range.addEventListener('dblclick', () => store.set(key, store.defaults[key]));
  value.addEventListener('click', async () => {
    const text = await prompt(title, String(store.num(key)), { hint: `${show(min)} … ${show(max)}`, check: (s) => {
      const v = Number(s.replace(',', '.'));
      return s === '' || !Number.isFinite(v) || v < min || v > max ? t('slider_dialog_format_error') : '';
    } });
    if (text !== undefined) store.set(key, snap(Number(text.replace(',', '.'))));
  });
  const node = h('div', { class: 'slider' }, h('div', { class: 'title' }, title), h('div', { class: 'line' }, range, value));
  return store.bind(node, [key], () => {
    const v = clamp(store.num(key), min, max);
    range.value = v;
    range.style.setProperty('--p', `${((v - min) / (max - min)) * 100}%`);
    range.setAttribute('aria-valuetext', show(v));
    value.textContent = show(v);
  });
}

// options: [[value, text, detail]]
export function choose(title, options, current) {
  let picked;
  const list = h('div', { role: 'radiogroup' }, options.map(([v, text, detail]) => h('button', {
    class: 'row', role: 'radio', 'aria-checked': String(v === current), onclick: () => { picked = v; closeDialog(list); },
  }, h('span', { class: 'radio' }), h('div', { class: 'text' }, h('div', { class: 'title' }, text), detail && h('div', { class: 'summary' }, detail)))));
  return dialog({ title, body: list, wide: true, buttons: [[t('win_cancel'), () => null]] }).then(() => picked);
}
export function listRow(store, key, { title, options, onchange }) {
  const get = () => (typeof options === 'function' ? options() : options);
  const node = row({ title, summary: ' ', onclick: async () => {
    const v = await choose(title, get(), store.get(key));
    if (v !== undefined && (!onchange || (await onchange(v)) !== false)) store.set(key, v);
  } });
  return store.bind(node, [key], () => node.setSummary((get().find((o) => o[0] === store.get(key)) || ['', t('value_not_set')])[1]));
}

export function card({ title, symbol, enable, body, quiet }) {
  const inner = h('div', {}, body);
  const holder = h('div', { class: 'body' }, inner);
  if (!enable) return h('section', { class: 'card' }, title && h('div', { class: `head ${quiet ? 'quiet' : ''}` }, symbol, h('span', {}, title)), holder);
  const head = h('button', { class: 'head toggle', role: 'switch', onclick: () => dsp.set(enable, !dsp.bool(enable)) }, symbol, h('span', {}, title), h('span', { class: 'switch', style: { flex: 'none' } }));
  const node = h('section', { class: 'card' }, head, holder);
  return dsp.bind(node, [enable], () => {
    const v = dsp.bool(enable);
    node.classList.toggle('on', v);
    holder.classList.toggle('closed', !v);
    head.setAttribute('aria-checked', v);
  });
}
