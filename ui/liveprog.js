// Liveprog: sliders for the parameters of a script and the script editor.
import { EEL } from './generated.js';
import { app, call, choose, dialog, dsp, h, iconButton, menu, on, openPage, state, t, toast } from './core.js';
import { parse, setValue } from './script.js';

const stem = (name) => name.split('/').pop().replace(/\.[^.]+$/, '');
export const activeScript = () => dsp.get('liveprog_file').split('/').pop();
export const readScript = (name) => call('fs.read', { folder: 'Liveprog', name }).then((r) => r.text);

export async function openParams() {
  const name = activeScript();
  let code, waiting;
  try { code = await readScript(name); } catch { return toast(t('liveprog_not_found')); }
  const write = () => {
    // One write at a time; the last position of a slider always arrives.
    if (waiting) { waiting = 'again'; return; }
    waiting = 'busy';
    call('fs.write', { folder: 'Liveprog', name, text: code, overwrite: true }).catch((e) => toast(e.message)).finally(() => { const again = waiting === 'again'; waiting = null; if (again) write(); });
  };
  const body = h('div', { class: 'card', style: { padding: '8px 0' } });
  const draw = () => {
    const { params } = parse(code);
    body.replaceChildren(...params.map((p) => {
      const put = (v) => { p.value = v; code = setValue(code, p, v); write(); };
      if (p.options) {
        const summary = h('div', { class: 'summary' }, p.options[p.value] ?? String(p.value));
        return h('button', { class: 'row', onclick: async () => {
          const v = await choose(p.text, p.options.map((o, i) => [i, o]), p.value);
          if (v !== undefined) { put(v); summary.textContent = p.options[v]; }
        } }, h('div', { class: 'text' }, h('div', { class: 'title' }, p.text), summary));
      }
      const range = h('input', { type: 'range', min: String(p.min), max: String(p.max), step: 'any', 'aria-label': p.text }), value = h('span', { class: 'value' });
      const show = () => { range.value = p.value; range.style.setProperty('--p', `${((p.value - p.min) / (p.max - p.min)) * 100}%`); value.textContent = p.value.toFixed(p.digits); };
      const snap = (v) => Number(Math.min(p.max, Math.max(p.min, Math.round(v / p.step) * p.step)).toFixed(p.digits));
      const move = (v) => { const s = snap(v); if (s !== p.value) put(s); show(); };
      range.addEventListener('input', () => move(+range.value));
      range.addEventListener('keydown', (e) => { const d = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1 }[e.key]; if (d) { e.preventDefault(); move(p.value + d * p.step); } });
      range.addEventListener('dblclick', () => { if (p.def !== undefined) move(p.def); });
      show();
      return h('div', { class: 'slider' }, h('div', { class: 'title' }, p.text), h('div', { class: 'line' }, range, value));
    }));
  };
  draw();
  const { params, description } = parse(code);
  openPage(stem(name), [description && h('div', { class: 'empty', style: { padding: '4px 4px 14px', 'text-align': 'start' } }, description), body], {
    actions: params.some((p) => p.def !== undefined) && iconButton('settings_backup_restore', t('action_restore_defaults'), () => {
      for (const p of parse(code).params) if (p.def !== undefined) code = setValue(code, p, p.def);
      write();
      draw();
    }),
  });
}

// ---------------------------------------------------------------- editor
const KEYWORDS = new Set([...EEL.editor_eel_keywords, ...EEL.editor_eel_constants]), FUNCTIONS = new Set(EEL.editor_eel_functions.map((f) => f.replace(/\(.*$/, ''))), VARIABLES = new Set(EEL.editor_predef_vars);
const TOKENS = /(\/\/[^\n]*|\/\*[\s\S]*?(?:\*\/|$))|("(?:\\.|[^"\\\n])*"?)|(^@\w+)|(\$?\b0x[\da-f]+|\$\w+|\b\d+\.?\d*(?:e[-+]?\d+)?|\.\d+)|([A-Za-z_][\w.]*)/gim;
function colour(code) {
  const out = document.createDocumentFragment();
  let at = 0;
  for (const m of code.matchAll(TOKENS)) {
    const word = m[5], kind = m[1] ? 'c' : m[2] ? 's' : m[3] ? 'k' : m[4] ? 'n' : KEYWORDS.has(word) ? 'k' : FUNCTIONS.has(word) ? 'f' : VARIABLES.has(word) ? 'v' : '';
    if (!kind) continue;
    if (m.index > at) out.append(code.slice(at, m.index));
    out.append(h('span', { class: `tok-${kind}` }, m[0]));
    at = m.index + m[0].length;
  }
  out.append(`${code.slice(at)}\n`);
  return out;
}

export async function openEditor(name) {
  let saved;
  try { saved = (await readScript(name)).replace(/\r\n/g, '\n'); } catch { return toast(t('editor_open_fail')); }
  const area = h('textarea', { spellcheck: false, autocapitalize: 'off', wrap: 'off', 'aria-label': name }), paint = h('pre', { 'aria-hidden': 'true' }), numbers = h('div', { class: 'lines', 'aria-hidden': 'true' });
  const box = h('div', { class: 'editor' }, h('div', { class: 'sheet' }, numbers, paint, area)), output = h('div', { class: 'console', role: 'log' }), place = h('span', { class: 'summary', style: { padding: '0 12px', 'align-self': 'center' } });
  area.value = saved;
  const draw = () => {
    paint.replaceChildren(colour(area.value));
    numbers.textContent = Array.from({ length: area.value.split('\n').length }, (_, i) => i + 1).join('\n');
    page?.setTitle(`${stem(name)}${area.value === saved ? '' : ' •'}`);
  };
  const where = () => { const before = area.value.slice(0, area.selectionStart).split('\n'); place.textContent = t('editor_source_position', before.length, before.at(-1).length + 1); };
  let page, frame;
  area.addEventListener('input', () => { cancelAnimationFrame(frame); frame = requestAnimationFrame(draw); });
  for (const n of ['keyup', 'click', 'input', 'focus']) area.addEventListener(n, where);
  const type = (s) => { area.focus(); document.execCommand('insertText', false, s); };
  area.addEventListener('keydown', (e) => {
    if (e.key === 'Tab' && !e.ctrlKey) { e.preventDefault(); type('\t'); }
    if (!e.ctrlKey) return;
    const k = e.key.toLowerCase();
    if (k === 's') { e.preventDefault(); save(); }
    if (k === 'f' || k === 'h') { e.preventDefault(); find(); }
    if (e.key === 'Enter') { e.preventDefault(); run(); }
  });

  const save = async () => {
    try { await call('fs.write', { folder: 'Liveprog', name, text: area.value, overwrite: true }); saved = area.value; draw(); return true; } catch (e) { toast(e.message); return false; }
  };
  const say = (text, style) => {
    const end = output.scrollTop + output.clientHeight > output.scrollHeight - 12;
    output.append(h('div', { class: style }, text));
    while (output.children.length > 500) output.firstChild.remove();
    if (end) output.scrollTop = output.scrollHeight;
  };
  const run = async () => {
    if (!(await save())) return;
    output.replaceChildren();
    if (!dsp.bool('powered_on') || !state.audio?.active) {
      if (await dialog({ title: t('editor_engine_down_title'), body: t('editor_engine_down'), buttons: [[t('close'), () => null], !dsp.bool('powered_on') && [t('win_turn_on'), true]].filter(Boolean) })) dsp.set('powered_on', true);
      else return;
    }
    if (!dsp.bool('liveprog_enable')) { dsp.set('liveprog_enable', true); toast(t('editor_liveprog_enabled')); }
    dsp.set('liveprog_file', `Liveprog/${name}`);
    await call('engine.reload');
    say(t('editor_script_launched'));
  };
  const stop = on('engine', (e) => {
    if (e.kind === 'liveprogOutput') say(e.text.replace(/\n$/, ''));
    if (e.kind === 'liveprogResult' && e.file.endsWith(name)) say(e.text || (e.code > 0 ? t('success') : t('message_liveprog_compile_fail')), e.code > 0 ? 'good' : 'bad');
  });

  // Find and replace
  const what = h('input', { placeholder: t('editor_search_keyword'), 'aria-label': t('editor_search_keyword'), spellcheck: false }), by = h('input', { placeholder: t('editor_replacement'), 'aria-label': t('editor_replacement'), spellcheck: false });
  const jump = (d) => {
    const s = area.value.toLowerCase(), w = what.value.toLowerCase();
    if (!w) return;
    let i = d > 0 ? s.indexOf(w, area.selectionEnd) : s.lastIndexOf(w, area.selectionStart - 1);
    if (d < 0 && area.selectionStart === 0) i = -1;
    if (i < 0) i = d > 0 ? s.indexOf(w) : s.lastIndexOf(w);
    if (i < 0) return toast(t('autoeq_no_results'));
    area.focus();
    area.setSelectionRange(i, i + w.length);
    const line = s.slice(0, i).split('\n').length, high = area.scrollHeight / s.split('\n').length;
    box.scrollTop = Math.max(0, line * high - box.clientHeight / 2);
    where();
  };
  const all = () => {
    if (!what.value) return;
    const text = area.value.replace(new RegExp(what.value.replace(/[.*+?^${}()|[\]\\]/g, '\\$&'), 'gi'), () => by.value);
    if (text !== area.value) { area.focus(); area.select(); document.execCommand('insertText', false, text); area.setSelectionRange(0, 0); }
  };
  const bar = h('div', { class: 'findbar', hidden: true, style: { display: 'none' } }, what, iconButton('keyboard_arrow_up', t('editor_find_previous_match'), () => jump(-1)), iconButton('keyboard_arrow_down', t('editor_find_next_match'), () => jump(1)), by,
    h('button', { class: 'text-button', onclick: () => { if (area.value.slice(area.selectionStart, area.selectionEnd).toLowerCase() === what.value.toLowerCase() && what.value) type(by.value); jump(1); } }, t('win_replace')), h('button', { class: 'text-button', onclick: all }, t('editor_replace_all')), iconButton('close', t('close'), () => find()));
  what.addEventListener('keydown', (e) => { if (e.key === 'Enter') { e.preventDefault(); jump(e.shiftKey ? -1 : 1); } });
  const find = () => { const hidden = bar.style.display === 'none'; bar.style.display = hidden ? '' : 'none'; if (hidden) { const s = area.value.slice(area.selectionStart, area.selectionEnd); if (s && !s.includes('\n')) what.value = s; what.select(); } else area.focus(); };
  const size = () => { box.style.fontSize = `${app.num('editor_size')}px`; };
  app.bind(box, ['editor_size'], size);

  const history = (command, message) => () => { area.focus(); if (!document.execCommand(command)) toast(message); };
  page = openPage(stem(name), h('div', { style: { flex: '1', display: 'flex', 'flex-direction': 'column', 'min-height': '0' } }, bar, box, output), {
    fill: true,
    actions: [place, iconButton('undo', t('undo'), history('undo', t('editor_cannot_undo'))), iconButton('redo', t('redo'), history('redo', t('editor_cannot_redo'))), iconButton('play_arrow', `${t('editor_run')} (Ctrl+Enter)`, run), iconButton('save', `${t('editor_save')} (Ctrl+S)`, save),
      iconButton('more_vert', t('win_more'), (e) => menu(e.currentTarget, [
        [t('editor_find_and_replace'), find, 'find_replace'],
        [t('editor_text_size'), async () => { const v = await choose(t('editor_text_size'), [11, 12, 13, 14, 16, 18, 20].map((n) => [String(n), String(n)]), app.get('editor_size')); if (v) app.set('editor_size', v); }, 'format_size'],
        [t('editor_docs'), () => call('open', { url: 'https://github.com/james34602/EEL_VM#readme' }), 'help'],
      ]))],
    onclose: stop,
    ask: async () => {
      if (area.value === saved) return true;
      const v = await dialog({ title: t('editor_save_prompt_title'), body: t('editor_save_prompt'), buttons: [[t('win_cancel'), () => null], [t('geq_cancel'), 'leave'], [t('editor_save'), 'save']] });
      return v === 'leave' || (v === 'save' && (await save()));
    },
  });
  draw();
  where();
  area.focus();
  area.setSelectionRange(0, 0);
  return page;
}
