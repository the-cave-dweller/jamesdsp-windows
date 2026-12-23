// Stands in for the Windows program while the interface is developed in a
// browser. It is not shipped. ?mode=capture&state=no_apo&lang=es&dark=0
import { pchip } from './surfaces.js';

export function start(receive) {
  const q = new URLSearchParams(location.search), read = (k, d) => { try { return JSON.parse(localStorage.getItem(k)) || d; } catch { return d; } };
  const dsp = read('dsp', {}), app = read('app', { mode: q.get('mode') ?? 'apo' }), files = read('files', null) || {
    Convolver: { 'BestAudio_Impulse.wav': 'RIFF', 'Room.irs': 'RIFF' }, DDC: { 'AKG_K701.vdc': 'x', 'HD650.vdc': 'x' }, Presets: {},
    Liveprog: { '3BandSplitting.eel': "desc: 3-Band splitting\n//tags: iir splitting\n\nfreqSplit1:400<1,24000,1>Split 1 at frequency (Hz)\nfreqSplit2:10000<1,24000,1>Split 2 at frequency (Hz)\nmode:0<0,2,1{Off,Soft,Hard}>Mode\nmix:0.5<0,1,0.01>Mix\n\n@init\nfreqSplit1 = 400;\nfreqSplit2 = 10000;\nmode = 0;\nmix = 0.5;\nprintf(\"hello\\n\");\n\n@sample\nspl0 = spl0 * mix;\n" } };
  if (q.has('mode')) app.mode = q.get('mode');
  if (q.has('lang')) app.language = q.get('lang');
  const save = () => { localStorage.setItem('dsp', JSON.stringify(dsp)); localStorage.setItem('app', JSON.stringify(app)); localStorage.setItem('files', JSON.stringify(files)); };
  const event = (name, data) => setTimeout(() => receive({ event: name, data }), 0);
  const devices = [
    { id: 'a', name: 'Headphones (USB DAC)', kind: 'usb', isDefault: true, apo: q.get('state') === 'no_apo' ? 'none' : 'installed' },
    { id: 'b', name: 'Speakers (Realtek Audio)', kind: 'speaker', isDefault: false, apo: 'none' }, { id: 'c', name: 'Odyssey G9 (NVIDIA HDMI)', kind: 'hdmi', isDefault: false, apo: 'damaged' }];
  const audio = () => {
    const on = dsp.powered_on !== 'false', code = !app.mode ? 'no_mode' : q.get('state') && !(q.get('state') === 'no_apo' && devices[0].apo !== 'none') ? q.get('state') : !on ? 'off' : 'running';
    return { mode: app.mode, active: code === 'running', code, detail: '', rate: 48000, channels: 2, device: devices[0], devices, protection: devices.every((d) => d.apo === 'none') };
  };
  const names = (f) => Object.keys(files[f]).sort((a, b) => a.localeCompare(b)).map((name) => ({ name, size: files[f][name].length }));
  const need = (f, n) => { if (files[f][n] === undefined) throw new Error('The file does not exist'); return files[f][n]; };
  const changed = (folder) => { save(); event('files', { folder }); };
  const pick = (accept) => new Promise((ok) => { const i = document.createElement('input'); i.type = 'file'; i.accept = accept; i.oncancel = () => ok(null); i.onchange = async () => ok([i.files[0].name, btoa(String.fromCharCode(...new Uint8Array(await i.files[0].arrayBuffer())))]); i.click(); });
  const api = {
    init: () => ({ dsp, app, audio: audio(), info: { version: '0.1.0 (browser)', windows: 'Windows 11 24H2 (26100)', webview: '159.0', language: navigator.language, dark: q.get('dark') !== '0' } }),
    'settings.set': ({ values }) => { Object.assign(dsp, values); save(); if ('powered_on' in values) event('audio', audio()); },
    'app.set': ({ values }) => { Object.assign(app, values); save(); event('audio', audio()); },
    curve: ({ freqs, gains, at }) => pchip([0, ...freqs, 24000], [gains[0], ...gains, gains.at(-1)], at),
    'fs.list': ({ folder }) => names(folder),
    'fs.read': ({ folder, name, binary }) => (binary ? { base64: files[folder][name].startsWith('base64:') ? files[folder][name].slice(7) : btoa(need(folder, name)) } : { text: need(folder, name) }),
    'fs.write': ({ folder, name, text, base64, overwrite }) => { if (files[folder][name] !== undefined && !overwrite) throw new Error('The file exists already'); files[folder][name] = text ?? (folder === 'Liveprog' ? atob(base64) : `base64:${base64}`); changed(folder); },
    'fs.rename': ({ folder, name, to }) => { files[folder][to] = need(folder, name); delete files[folder][name]; changed(folder); },
    'fs.copy': ({ folder, name, to }) => { files[folder][to] = need(folder, name); changed(folder); },
    'fs.delete': ({ folder, name }) => { need(folder, name); delete files[folder][name]; changed(folder); },
    'fs.import': async ({ folder, extensions }) => { const f = await pick(extensions.join()); if (f) { files[folder][f[0]] = `base64:${f[1]}`; save(); } return { added: f ? [f[0]] : [], refused: [] }; },
    'file.open': async ({ extensions }) => { const f = await pick(extensions.join()); return f && { name: f[0], base64: f[1] }; },
    'file.save': ({ name, text, base64 }) => { const a = document.createElement('a'); a.download = name; a.href = `data:application/octet-stream;base64,${base64 ?? btoa(text)}`; a.click(); return true; },
    'apo.install': async ({ id }) => { await new Promise((ok) => setTimeout(ok, 700)); devices.find((d) => d.id === id).apo = 'installed'; event('audio', audio()); return {}; },
    'apo.remove': async ({ id }) => { devices.find((d) => d.id === id).apo = 'none'; event('audio', audio()); return {}; },
    'engine.reload': () => { event('engine', { kind: 'liveprogOutput', code: 0, text: 'hello\n', file: '' }); event('engine', { kind: 'liveprogResult', code: 1, text: '', file: dsp.liveprog_file || '' }); },
    'profiles.list': () => devices.slice(0, 2).map((d) => ({ id: d.id, name: d.name })), 'assets.restore': () => 48, report: () => 'mode: integrated\nrate: 48000\n',
  };
  setInterval(() => { if (audio().active) receive({ event: 'level', data: { peak: 0.2 + Math.random() * 0.5, load: 0.03 + Math.random() * 0.01, skipped: 0 } }); }, 125);
  return async ({ id, method, params }) => {
    try { receive({ id, result: (await api[method]?.(params)) ?? null }); } catch (e) { receive({ id, error: e.message }); }
  };
}
