// Settings, with the sections of the mobile app plus what Windows needs.
import { LANGUAGES, THEMES } from './generated.js';
import { backupName, makeBackup, readBackup, restoreBackup, fromBase64, toBase64 } from './archive.js';
import { app, call, choose, closeDialog, confirm, dialog, h, icon, iconButton, inform, listRow, on, openPage, row, sliderRow, state, switchRow, t, toast } from './core.js';

const section = (title, ...rows) => [title && h('div', { class: 'section' }, title), h('div', { class: 'card' }, rows)];
export const deviceIcon = (kind) => ({ headphones: 'headphones', bluetooth: 'bluetooth', hdmi: 'settings_input_hdmi', speaker: 'speaker', usb: 'usb' }[kind] || 'device_unknown');
const failed = (e) => inform(t('win_failed'), e.message);

// ------------------------------------------------------------ appearance
export function applyTheme() {
  const dark = { light: false, dark: true }[app.get('theme_mode')] ?? !!state.info.dark, root = document.documentElement, name = app.get('theme');
  root.toggleAttribute('data-dark', dark);
  root.removeAttribute('style');
  const colours = THEMES[name]?.[dark ? 'dark' : 'light'];
  if (colours) {
    for (const [role, v] of Object.entries(colours)) root.style.setProperty(`--${role.replace(/[A-Z]/g, (c) => `-${c.toLowerCase()}`)}`, v);
    root.style.setProperty('--fab', 'var(--primary-container)');
    root.style.setProperty('--on-fab', 'var(--on-primary-container)');
  }
  if (dark && app.bool('pure_black')) { root.style.setProperty('--background', '#000'); root.style.setProperty('--surface', '#000001'); }
  const seen = getComputedStyle(document.body).backgroundColor.match(/\d+/g); // the frame of the window matches
  if (seen) call('window.colour', { colour: `#${seen.slice(0, 3).map((n) => Number(n).toString(16).padStart(2, '0')).join('')}` });
}
function themePicker() {
  const names = { default: 'theme_default', greenapple: 'theme_greenapple', strawberry: 'theme_strawberrydaiquiri', honey: 'theme_honey', tealturquoise: 'theme_tealturquoise', yinyang: 'theme_yinyang', yotsuba: 'theme_yotsuba', tidalwave: 'theme_tidalwave' };
  const dark = () => document.documentElement.hasAttribute('data-dark'), box = h('div', { class: 'themes', role: 'radiogroup', 'aria-label': t('appearance_app_theme') });
  const draw = () => box.replaceChildren(...Object.entries(names).map(([id, name]) => {
    const c = THEMES[id]?.[dark() ? 'dark' : 'light'] || (dark() ? { primary: '#d0bcff', surface: '#1c1b1f', background: '#1c1b1f', 'secondary-container': '#4a4458', 'primary-container': '#6750a4' } : { primary: '#6750a4', surface: '#fffbfe', background: '#fffbfe', 'secondary-container': '#e8def8', 'primary-container': '#eaddff' });
    return h('button', { class: 'theme', role: 'radio', 'aria-checked': String(app.get('theme') === id), onclick: () => app.set('theme', id) },
      h('div', { class: 'preview', style: { background: c.background, '--primary': c.primary, '--card': `color-mix(in srgb, ${c.surface}, ${c.primary} 8%)`, '--secondary-container': c['secondary-container'], '--fab': c['primary-container'] } }, h('i', { class: 'b' }), h('i', { class: 'a' }), h('i'), h('i'), h('i', { class: 'c' })), t(name));
  }));
  return app.bind(box, ['theme', 'theme_mode'], () => queueMicrotask(draw));
}
function appearance() {
  const own = (l) => { try { const s = new Intl.DisplayNames([l], { type: 'language' }).of(l); return s[0].toLocaleUpperCase(l) + s.slice(1); } catch { return l; } };
  openPage(t('appearance_section_header'), [
    section(t('appearance_title'),
      listRow(app, 'theme_mode', { title: t('appearance_theme_mode'), options: [['system', t('appearance_theme_mode_default')], ['light', t('appearance_theme_mode_light')], ['dark', t('appearance_theme_mode_dark')]] }),
      row({ title: t('appearance_app_theme') }), themePicker(),
      switchRow(app, 'pure_black', { title: t('appearance_pure_black_mode') }),
      switchRow(app, 'show_icons', { title: t('appearance_show_icons') })),
    section(t('win_language'), listRow(app, 'language', { title: t('win_language'), options: [['system', t('win_language_system')], ...LANGUAGES.map((l) => [l, own(l)]).sort((a, b) => a[1].localeCompare(b[1]))] })),
  ]);
}

// ------------------------------------------------------ audio processing
export async function installApo(device) {
  const yes = await dialog({ title: t('win_apo_install_title', device.name), body: state.audio.protection ? `${t('win_apo_install_text')}\n\n${t('win_apo_protection_text')}` : t('win_apo_install_text'), buttons: [[t('win_cancel'), () => null], [t('install'), true]] });
  if (yes !== true) return false;
  return apoTask(call('apo.install', { id: device.id }), t('win_apo_installed', device.name));
}
export async function removeApo(device) {
  if (!(await confirm(t('win_apo_remove_title', device.name), t('win_apo_remove_text')))) return false;
  return apoTask(call('apo.remove', { id: device.id }), t('win_apo_removed', device.name));
}
async function apoTask(task, done) {
  const body = h('div', {}, t('win_apo_working')), shown = dialog({ title: t('preparing'), body });
  try { const r = await task; closeDialog(body); await shown; if (r?.cancelled) { toast(t('win_apo_cancelled')); return false; } toast(done); return true; } catch (e) { if (body.isConnected) closeDialog(body); await failed(e); return false; }
}
const devices = () => state.audio?.devices || [];
export function modeChooser(current, pick) {
  const box = h('div', { class: 'modes', role: 'radiogroup' }), draw = (mode) => box.replaceChildren(...[['apo', 'settings_input_hdmi'], ['capture', 'cast']].map(([id, symbol]) => h('button', { class: 'mode', role: 'radio', 'aria-checked': String(mode === id), onclick: () => { draw(id); pick(id); } },
    h('h3', {}, icon(symbol), t(`win_mode_${id}`)), h('p', {}, t(`win_mode_${id}_text`)), h('p', {}, h('b', {}, t(`win_mode_${id}_needs`))))));
  draw(current);
  return box;
}

const kindOrder = (a, b) => Number(b.isDefault) - Number(a.isDefault) || a.name.localeCompare(b.name);
export function captureRows() {
  const names = (none) => [['', none], ...devices().slice().sort(kindOrder).map((d) => [d.id, d.name + (d.isDefault ? ` · ${t('win_default_output')}` : '')])];
  const source = listRow(app, 'capture_source', { title: t('win_capture_source'), options: () => names(t('win_capture_automatic')) }), output = listRow(app, 'capture_output', { title: t('win_capture_output'), options: () => names(t('win_capture_choose')) });
  const stop = on('audio', () => { if (!source.isConnected) return stop(); for (const n of [[source, 'capture_source', 'win_capture_automatic'], [output, 'capture_output', 'win_capture_choose']]) n[0].setSummary((names(t(n[2])).find((o) => o[0] === app.get(n[1])) || ['', t('win_disconnected')])[1]); return undefined; });
  return [source, output];
}
function audioPage() {
  const body = h('div');
  const draw = () => {
    const mode = app.get('mode');
    body.replaceChildren(h('div', { class: 'section' }, t('win_mode')), modeChooser(mode, (m) => app.set('mode', m)), ...(mode === 'apo' ? [
      ...section(t('win_apo_devices'), ...(devices().length ? devices().slice().sort(kindOrder).map((d) => row({
        title: d.name, symbol: deviceIcon(d.kind), summary: [d.isDefault && t('win_default_output'), t({ none: 'win_apo_none', installed: 'win_apo_installed_state', damaged: 'win_apo_damaged' }[d.apo])].filter(Boolean).join(' · '), role: 'switch', checked: d.apo !== 'none',
        end: h('span', { class: 'switch' }), onclick: () => (d.apo === 'none' ? installApo(d) : d.apo === 'damaged' ? repair(d) : removeApo(d)) })) : [h('div', { class: 'empty' }, t('win_no_outputs'))])),
      h('div', { class: 'note' }, icon('info'), h('div', { class: 'text' }, t('win_apo_note'))),
    ] : mode === 'capture' ? [
      ...section(t('win_capture'), ...captureRows(), switchRow(app, 'capture_switch_default', { title: t('win_capture_switch'), summary: [t('win_capture_switch_off'), t('win_capture_switch_on')] }),
        sliderRow(app, 'capture_delay', { title: t('win_capture_delay'), min: 5, max: 200, unit: 'ms', digits: 0 }),
        switchRow(app, 'capture_suspend', { title: t('powersave_suspend'), summary: [t('powersave_suspend_off'), t('powersave_suspend_on')] })),
      h('div', { class: 'note' }, icon('info'), h('div', { class: 'text' }, t('win_capture_note'))),
    ] : []));
  };
  const repair = async (d) => { const v = await dialog({ title: d.name, body: t('win_apo_damaged_text'), buttons: [[t('win_cancel'), () => null], [t('win_apo_remove'), 'remove'], [t('win_apo_repair'), 'repair']] }); if (v === 'repair') installApo(d); if (v === 'remove') removeApo(d); };
  app.bind(body, ['mode'], draw);
  let last = '';
  const stop = on('audio', () => { const now = JSON.stringify(devices()); if (now !== last && app.get('mode') === 'apo') draw(); last = now; });
  openPage(t('win_audio_processing'), body, { onclose: stop });
}

// ------------------------------------------------------- device profiles
async function several(title, list, action) { // checkboxes
  const chosen = new Set(), box = h('div', {}, list.map((p) => { const n = row({ title: p.name, role: 'switch', checked: false, end: h('span', { class: 'switch' }), onclick: () => { const v = !chosen.has(p.id); chosen[v ? 'add' : 'delete'](p.id); n.setAttribute('aria-checked', v); } }); return n; }));
  return (await dialog({ title, wide: true, body: box, buttons: [[t('win_cancel'), () => null], [action, true]] })) === true ? [...chosen] : [];
}
export async function profileMenu() {
  const profiles = await call('profiles.list'), what = await choose(t('device_profile_status'), [['copy', t('device_profile_manage_copy')], ['delete', t('device_profile_manage_delete')]]);
  if (what === 'copy') {
    if (profiles.length < 2) return toast(t('device_profile_manage_copy_select_no_target'));
    const from = await choose(t('device_profile_manage_copy_select'), profiles.map((p) => [p.id, p.name]));
    if (!from) return undefined;
    const to = await several(t('device_profile_manage_paste_select'), profiles.filter((p) => p.id !== from), t('paste'));
    if (to.length) await call('profiles.copy', { from, to }).catch(failed);
  } else if (what === 'delete') {
    const ids = await several(t('win_profiles_delete'), profiles, t('delete'));
    if (ids.length) await call('profiles.delete', { ids }).catch(failed);
  }
  return undefined;
}
function profiles() {
  openPage(t('profiles_section_header'), section('', switchRow(app, 'profiles', { title: t('profiles_enable'), summary: [t('profiles_enable_summary_off'), t('profiles_enable_summary_on')] }),
    row({ title: t('profiles_info_title'), summary: t('win_profiles_text') }), row({ title: t('win_profiles_manage'), summary: t('win_profiles_manage_text'), onclick: profileMenu })));
}

// ---------------------------------------------------------------- backup
function backup() {
  openPage(t('backup_settings'), [section(t('backup_manual_backup'),
    row({ title: t('backup_create'), summary: t('win_backup_text'), symbol: 'save', onclick: async () => {
      try { if (await call('file.save', { name: backupName(), extensions: ['.tar.gz'], base64: toBase64(await makeBackup()) })) toast(t('win_backup_saved')); } catch (e) { failed(e); }
    } }),
    row({ title: t('backup_restore'), summary: t('backup_restore_summary'), symbol: 'settings_backup_restore', onclick: async () => {
      try {
        const f = await call('file.open', { extensions: ['.tar.gz', '.gz', '.tar'] });
        if (!f) return;
        const files = await readBackup(fromBase64(f.base64));
        const how = await dialog({ title: t('backup_restore'), body: t('win_restore_text', f.name), buttons: [[t('win_cancel'), () => null], [t('win_restore_clean'), 'clean'], [t('win_restore_merge'), 'merge']] });
        if (!how) return;
        await restoreBackup(files, how === 'clean');
        toast(t('win_restored'));
      } catch (e) { failed(e); }
    } })), h('div', { class: 'note' }, icon('info'), h('div', { class: 'text' }, t('win_backup_compatible')))]);
}

// ------------------------------------------------- the rest of the pages
function misc() {
  openPage(t('misc_settings'), [
    section(t('app_behavior'), switchRow(app, 'start_with_windows', { title: t('win_autostart'), summary: [t('win_autostart_off'), t('win_autostart_on')] }), switchRow(app, 'start_hidden', { title: t('win_start_hidden') }), switchRow(app, 'close_to_tray', { title: t('win_close_to_tray'), summary: [t('win_close_to_tray_off'), t('win_close_to_tray_on')] })),
    section(t('assets'), row({ title: t('troubleshooting_repair_assets'), summary: t('win_repair_text'), onclick: async () => { try { const n = await call('assets.restore'); toast(t('win_repaired', n)); } catch (e) { failed(e); } } }))]);
}
function troubleshooting() {
  const report = h('pre', { class: 'console', style: { height: 'auto', margin: '0', 'max-height': '360px', 'border-radius': '0' } });
  const read = async () => { report.textContent = await call('report').catch((e) => e.message); };
  read();
  openPage(t('troubleshooting'), [
    section(t('troubleshooting_actions'), row({ title: t('win_restart_audio'), summary: t('win_restart_audio_text'), symbol: 'refresh', onclick: async () => { await call('audio.restart').catch(failed); toast(t('win_restarted')); read(); } }), row({ title: t('win_open_logs'), symbol: 'folder_special', onclick: () => call('open', { folder: 'logs' }) })),
    section(t('win_report'), report)], { actions: iconButton('save', t('win_report_save'), () => call('file.save', { name: 'jamesdsp-report.txt', extensions: ['.txt'], text: report.textContent }).then((v) => v && toast(t('peq_export_success')), failed)) });
}
function about() {
  const link = (title, summary, url, symbol) => row({ title, summary, symbol, onclick: () => call('open', { url }) });
  openPage(t('about_settings'), [
    section(t('win_app_name'), row({ title: t('credits_version'), summary: state.info.version }), row({ title: t('credits_build_info'), summary: [state.info.windows, state.info.webview && `WebView2 ${state.info.webview}`].filter(Boolean).join(' · ') }), row({ title: t('win_licence'), summary: t('win_licence_text') })),
    section(t('credits'), link(t('win_credits_ui'), 'Tim Schneeberger (ThePBone)', 'https://github.com/thepbone/RootlessJamesDSP', 'github'), link(t('credits_dsp'), 'James Fung (james34602)', 'https://github.com/james34602/JamesDSPManager', 'github'), link('AutoEq', 'Jaakko Pasanen', 'https://github.com/jaakkopasanen/AutoEq', 'github'))]);
}
export function openSettings(page) {
  const go = { audio: audioPage, profiles }[page];
  if (go) return go();
  const entry = (title, summary, symbol, run) => row({ title, summary, symbol, onclick: run });
  return openPage(t('title_activity_settings'), h('div', { class: 'card' },
    entry(t('win_audio_processing'), t('win_audio_processing_text'), 'volume_up', audioPage), entry(t('appearance_section_header'), t('win_appearance_text'), 'color_lens', appearance), entry(t('profiles_section_header'), t('profiles_summary'), 'headphones', profiles),
    entry(t('backup_settings'), t('win_backup_summary'), 'settings_backup_restore', backup), entry(t('misc_settings'), t('win_misc_text'), 'tune_vertical_variant', misc), entry(t('troubleshooting'), t('win_troubleshooting_text'), 'troubleshoot', troubleshooting), entry(t('about_settings'), t('win_about_text'), 'info', about)));
}

export function openExcluded() {
  const apo = app.get('mode') === 'apo';
  openPage(t('action_blocked_apps'), [h('div', { class: 'note' }, icon('info'), h('div', { class: 'text' }, t(apo ? 'win_excluded_apo' : 'win_excluded_capture'))),
    section('', row({ title: t('win_volume_mixer'), summary: t('win_volume_mixer_text'), symbol: 'launch', onclick: () => call('open', { url: 'ms-settings:apps-volume' }) }))]);
}
