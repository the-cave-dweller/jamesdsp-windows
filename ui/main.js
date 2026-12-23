import { PRESET_KEYS } from './archive.js';
import { DEFAULTS, app, call, connect, confirm, dialog, dsp, goBack, h, icon, iconButton, lift, loadLanguage, menu, on, openPage, state, t, toast } from './core.js';
import { cards } from './dsp.js';
import { openLibrary, stem } from './library.js';
import { applyTheme, captureRows, deviceIcon, installApo, modeChooser, openExcluded, openSettings, profileMenu } from './settings.js';
import { redrawAll } from './surfaces.js';

const root = document.getElementById('app');
const audioText = (a) => {
  if (a.active && a.code === 'running') return [t(a.mode === 'apo' ? 'win_mode_apo' : 'win_mode_capture'), `${a.rate / 1000} kHz`, a.channels > 2 && t('win_channels', a.channels)].filter(Boolean).join(' · ');
  return t(`win_state_${a.code}`);
};

// What stops the sound from being processed, and the button that solves it.
function problem(a) {
  const act = {
    no_mode: () => welcome(), no_apo: () => installApo(a.device), damaged: () => openSettings('audio'), not_loaded: () => openSettings('audio'),
    same: () => openSettings('audio'), source: () => openSettings('audio'), output: () => openSettings('audio'), no_output: () => openSettings('audio'),
  }[a.code];
  if (!act) return null;
  return h('button', { class: 'note problem', onclick: act }, icon('warning'), h('div', { class: 'text' }, h('b', {}, t(`win_problem_${a.code}`, a.device?.name || '')), h('div', {}, t(`win_problem_${a.code}_text`), a.detail ? `\n${a.detail}` : '')), icon('chevron_right'));
}

function mainScreen() {
  const bar = h('header', { class: 'topbar' }, h('h1', {}, 'JamesDSP'));
  const note = h('div'), device = h('button', { class: 'row' }), meter = h('i'), load = h('span', { class: 'summary', style: { flex: 'none', 'font-variant-numeric': 'tabular-nums' } });
  device.addEventListener('click', () => (app.bool('profiles') ? profileMenu() : openSettings('audio')));
  const status = () => {
    const a = state.audio;
    if (!a) return;
    note.replaceChildren(problem(a) || '');
    device.replaceChildren(icon(deviceIcon(a.device?.kind)), h('div', { class: 'text' }, h('div', { class: 'title' }, a.device?.name || t('win_no_outputs')), h('div', { class: 'summary' }, (app.bool('profiles') ? `${t('device_profile_status')} · ` : '') + audioText(a)), h('div', { class: 'meter', 'aria-hidden': 'true' }, meter)), load);
    if (!a.active) { meter.style.width = '0'; load.textContent = ''; }
  };
  on('audio', (a) => { state.audio = a; status(); });
  on('level', (l) => { if (!state.audio?.active) return; const db = l.peak > 0 ? 20 * Math.log10(l.peak) : -99; meter.style.width = `${Math.max(0, Math.min(100, ((db + 60) / 60) * 100))}%`; load.textContent = `${(l.load * 100).toFixed(1)} %`; load.title = t('win_load'); });
  app.bind(device, ['profiles'], status);

  const content = h('main', { class: 'content' }, note, h('section', { class: 'card' }, device), cards());
  lift(content, bar);
  const power = h('button', { class: 'fab', title: t('power_button_alt'), 'aria-label': t('power_button_alt'), onclick: () => dsp.set('powered_on', !dsp.bool('powered_on')) }, icon('power_settings'));
  dsp.bind(power, ['powered_on'], () => { power.classList.toggle('off', !dsp.bool('powered_on')); power.setAttribute('aria-pressed', dsp.bool('powered_on')); });
  const bottom = h('footer', { class: 'bottombar' }, iconButton('settings', t('action_settings'), () => openSettings()), h('span', { class: 'space' }), iconButton('folder_special', t('action_presets'), () => openLibrary('Presets')), iconButton('app_blocking', t('action_blocked_apps'), openExcluded),
    iconButton('more_vert', t('win_more'), (e) => menu(e.currentTarget, [[t('action_revert'), revert, 'history'], [t('profiles_section_header'), () => openSettings('profiles'), 'headphones'], [t('win_quit'), () => call('quit'), 'power_settings']])), power);
  root.replaceChildren(h('div', { class: 'frame' }, bar, content, bottom));
  status();
}
async function revert() {
  if (await confirm(t('revert_confirmation_title'), t('revert_confirmation'))) dsp.setAll(Object.fromEntries(PRESET_KEYS.map((k) => [k, DEFAULTS[k]])));
}

// First start: which way of processing the sound.
function welcome() {
  let mode = app.get('mode') || 'apo';
  const extra = h('div', { style: { 'margin-top': '14px' } }), draw = () => extra.replaceChildren(...(mode === 'capture' ? [h('div', { class: 'card' }, captureRows()), h('div', { class: 'note' }, icon('info'), h('div', { class: 'text' }, t('win_capture_note')))] : []));
  const page = openPage(t('win_welcome'), [h('div', { class: 'empty', style: { padding: '4px 4px 18px', 'text-align': 'start' } }, t('win_welcome_text')), modeChooser(mode, (m) => { mode = m; draw(); }), extra,
    h('div', { style: { display: 'flex', 'justify-content': 'end', padding: '12px 0' } }, h('button', { class: 'filled', onclick: async () => {
      app.set('mode', mode);
      page.close();
      const d = state.audio?.device;
      if (mode === 'apo' && d?.apo === 'none') await installApo(d);
    } }, t('continue_action')))]);
  draw();
}

const ERRORS = { convolverError: 'message_irs_corrupt', ddcError: 'message_vdc_corrupt' };
const missing = new Map(); // file: when it was said; every new stream says it again
on('engine', (e) => {
  if (e.kind === 'fileMissing' && !(Date.now() - missing.get(e.file) < 600000)) { missing.set(e.file, Date.now()); toast(t('win_file_missing', stem(e.file))); }
  if (e.kind === 'convolverError') toast(t(e.text === 'params' ? 'message_convolver_advimp_invalid' : ERRORS.convolverError));
  if (e.kind === 'ddcError') toast(t(ERRORS.ddcError));
  if (e.kind === 'liveprogResult' && e.code <= 0 && !document.querySelector('.editor')) toast(`${t('message_liveprog_compile_fail')}${e.text ? `\n${stem(e.file)}: ${e.text}` : ''}`);
});
on('problem', (d) => toast(d.text));
on('dsp', (values) => dsp.load(values)); // a device profile, or the tray menu
on('theme', (d) => { state.info.dark = d.dark; applyTheme(); redrawAll(); });
on('show', (d) => { if (d?.page) openSettings(d.page); });
window.goBack = goBack;
window.addEventListener('contextmenu', (e) => { if (!e.target.closest('input, textarea, .console')) e.preventDefault(); });

async function start() {
  await connect();
  const s = await call('init');
  state.info = s.info;
  state.audio = s.audio;
  dsp.load(s.dsp);
  app.load(s.app);
  await loadLanguage(app.get('language'), s.info.language);
  app.bind(root, ['theme', 'theme_mode', 'pure_black'], () => { applyTheme(); redrawAll(); });
  mainScreen();
  let shown = app.get('language');
  app.bind(document.body, ['language'], async () => { if (app.get('language') !== shown) { shown = app.get('language'); await loadLanguage(shown, s.info.language); while (goBack()); mainScreen(); openSettings(); } });
  call('ready').catch(() => {});
  if (!app.get('mode')) welcome();
}
start().catch((e) => { document.body.textContent = `JamesDSP: ${e.message}`; });
