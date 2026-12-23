// Presets (.tar) and backups (.tar.gz) of the mobile app, both directions.
import { DEFAULTS, call, dsp, t } from './core.js';
import { parse, setValue } from './script.js';

const GROUPS = { // file of shared preferences: the settings inside
  dsp_output_control: ['limiter_threshold', 'limiter_release', 'output_postgain'],
  dsp_compander: ['compander_enable', 'compander_timeconstant', 'compander_granularity', 'compander_tftransforms', 'compander_response'],
  dsp_bass: ['bass_enable', 'bass_max_gain'],
  dsp_equalizer: ['eq_enable', 'eq_filter_type', 'eq_interpolation', 'eq_bands'],
  dsp_parametriceq: ['peq_enable', 'peq_bands', 'peq_preamp'],
  dsp_graphiceq: ['geq_enable', 'geq_nodes'],
  dsp_ddc: ['ddc_enable', 'ddc_file'],
  dsp_convolver: ['convolver_enable', 'convolver_file', 'convolver_sample_rate_files', 'convolver_mode', 'convolver_adv_imp'],
  dsp_liveprog: ['liveprog_enable', 'liveprog_file'],
  dsp_tube: ['tube_enable', 'tube_drive'],
  dsp_stereowide: ['stereowide_enable', 'stereowide_mode'],
  dsp_crossfeed: ['bs2b_crossfeed_enable', 'bs2b_crossfeed_mode'],
  dsp_reverb: ['reverb_enable', 'reverb_preset'],
};
export const PRESET_KEYS = Object.values(GROUPS).flat();
const FLOATS = new Set(['limiter_threshold', 'limiter_release', 'output_postgain', 'compander_timeconstant', 'compander_granularity', 'bass_max_gain', 'peq_preamp', 'tube_drive', 'stereowide_mode']);
export const LIBRARIES = { Convolver: ['.wav', '.irs', '.flac'], DDC: ['.vdc'], Liveprog: ['.eel'], Presets: ['.tar'] };

const encoder = new TextEncoder(), decoder = new TextDecoder();

export function fromBase64(s) { const raw = atob(s), out = new Uint8Array(raw.length); for (let i = 0; i < raw.length; i++) out[i] = raw.charCodeAt(i); return out; }
export function toBase64(bytes) { let s = ''; for (let i = 0; i < bytes.length; i += 32768) s += String.fromCharCode(...bytes.subarray(i, i + 32768)); return btoa(s); }

// ------------------------------------------------------------------- tar
export function pack(entries) { // [[name, bytes or text]]
  const parts = [];
  for (const [name, content] of entries) {
    const data = typeof content === 'string' ? encoder.encode(content) : content, path = encoder.encode(name);
    if (path.length > 100) { // GNU long name
      parts.push(header(encoder.encode('././@LongLink'), path.length + 1, 'L'), padded(new Uint8Array([...path, 0])));
    }
    parts.push(header(path.subarray(0, 100), data.length, '0'), padded(data));
  }
  parts.push(new Uint8Array(1024));
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let at = 0;
  for (const p of parts) { out.set(p, at); at += p.length; }
  return out;
}
const padded = (data) => { const out = new Uint8Array(Math.ceil(data.length / 512) * 512); out.set(data); return out; };
function header(name, size, type) {
  const b = new Uint8Array(512);
  const put = (at, s) => b.set(encoder.encode(s), at);
  const octal = (at, width, v) => put(at, `${v.toString(8).padStart(width - 1, '0')}\0`);
  b.set(name);
  octal(100, 8, 0o644); octal(108, 8, 0); octal(116, 8, 0);
  octal(124, 12, size); octal(136, 12, Math.floor(Date.now() / 1000));
  put(148, '        ');
  put(156, type);
  put(257, 'ustar\x0000');
  put(148, `${b.reduce((a, v) => a + v, 0).toString(8).padStart(6, '0')}\0 `);
  return b;
}
export function unpack(bytes) {
  const out = new Map();
  const text = (at, n) => { const s = bytes.subarray(at, at + n), end = s.indexOf(0); return decoder.decode(end < 0 ? s : s.subarray(0, end)); };
  let long = '';
  for (let at = 0; at + 512 <= bytes.length;) {
    let name = text(at, 100);
    if (!name) break;
    const size = parseInt(text(at + 124, 12).trim() || '0', 8), type = String.fromCharCode(bytes[at + 156] || 48);
    if (!Number.isFinite(size) || at + 512 + size > bytes.length) throw new Error(t('filelibrary_corrupted'));
    const prefix = text(at + 257, 5) === 'ustar' ? text(at + 345, 155) : '';
    const data = bytes.subarray(at + 512, at + 512 + size);
    if (type === 'L') long = decoder.decode(data).replace(/\0.*$/s, '');
    else {
      if (long) { name = long; long = ''; } else if (prefix) name = `${prefix}/${name}`;
      if (type === '0') out.set(name.replace(/\\/g, '/').replace(/^\.\//, ''), data);
    }
    at += 512 + Math.ceil(size / 512) * 512;
  }
  return out;
}
async function through(bytes, stream) { return new Uint8Array(await new Response(new Blob([bytes]).stream().pipeThrough(stream)).arrayBuffer()); }

// ---------------------------------------------- shared preferences (XML)
const escapeXml = (s) => s.replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
function toXml(keys, values) {
  const rows = keys.map((k) => {
    const v = values[k] ?? DEFAULTS[k];
    if (k.endsWith('_enable')) return `    <boolean name="${k}" value="${v}" />`;
    if (FLOATS.has(k)) return `    <float name="${k}" value="${Number(v)}" />`;
    return `    <string name="${k}">${escapeXml(v)}</string>`;
  });
  return `<?xml version='1.0' encoding='utf-8' standalone='yes' ?>\n<map>\n${rows.join('\n')}\n</map>\n`;
}
function fromXml(text, into) {
  const doc = new DOMParser().parseFromString(text, 'text/xml');
  if (doc.querySelector('parsererror')) throw new Error(t('filelibrary_corrupted'));
  for (const node of doc.documentElement.children) {
    const k = node.getAttribute('name');
    if (!PRESET_KEYS.includes(k)) continue;
    let v = node.getAttribute('value') ?? node.textContent;
    if (FLOATS.has(k)) { if (!Number.isFinite(Number(v))) continue; v = String(Math.round(Number(v) * 1e4) / 1e4); }
    // Older versions kept the whole path of the phone.
    if (/^(ddc|convolver|liveprog)_file$/.test(k)) v = v.replace(/\\/g, '/').split('/').slice(-2).join('/');
    into[k] = v;
  }
}
const describe = (m) => Object.entries(m).map(([k, v]) => `${k}=${v}`).join('\n');
function metadata(files) {
  const bytes = files.get('metadata');
  return bytes ? Object.fromEntries(decoder.decode(bytes).split('\n').filter((l) => l.includes('=')).map((l) => [l.slice(0, l.indexOf('=')), l.slice(l.indexOf('=') + 1).trim()])) : {};
}
const base = (path) => path.split('/').pop();
export const safeName = (s) => s.replace(/[\\/:*?"<>|\x00-\x1f]/g, '_').replace(/[. ]+$/, '').trim();

// --------------------------------------------------------------- presets
export async function makePreset() {
  const values = dsp.values, files = Object.entries(GROUPS).map(([f, keys]) => [`${f}.xml`, toXml(keys, values)]);
  const info = { version: '3', app_version: 'windows', app_flavor: 'windows', liveprog_included: 'false', min_version_code: '26' };
  const script = base(dsp.get('liveprog_file'));
  if (script) {
    try { files.push(['liveprog', (await call('fs.read', { folder: 'Liveprog', name: script })).text]); info.liveprog_included = 'true'; } catch { /* the script is gone */ }
  }
  files.push(['metadata', describe(info)]);
  return pack(files);
}
export async function applyPreset(bytes) {
  const files = unpack(bytes), info = metadata(files);
  if (info.is_backup === 'true') throw new Error(t('filelibrary_is_backup_not_preset'));
  // What the preset does not mention goes back to its default.
  const values = Object.fromEntries(PRESET_KEYS.map((k) => [k, DEFAULTS[k]]));
  let known = 0;
  for (const [name, data] of files) if (/^dsp_\w+\.xml$/.test(base(name))) { fromXml(decoder.decode(data), values); known++; }
  if (!known) throw new Error(t('filelibrary_corrupted'));
  const script = files.get('liveprog'), target = safeName(base(values.liveprog_file));
  if (script && target) await mergeScript(target, decoder.decode(script));
  dsp.setAll(values);
}
async function mergeScript(name, incoming) {
  let current;
  try { current = (await call('fs.read', { folder: 'Liveprog', name })).text; } catch { /* new here */ }
  if (current === undefined) return void await call('fs.write', { folder: 'Liveprog', name, text: incoming });
  let merged = current;
  const mine = new Map(parse(current).params.map((p) => [p.key, p]));
  for (const p of parse(incoming).params) if (mine.has(p.key) && mine.get(p.key).value !== p.value) merged = setValue(merged, mine.get(p.key), p.value);
  if (merged !== current) await call('fs.write', { folder: 'Liveprog', name, text: merged, overwrite: true });
}

// --------------------------------------------------------------- backups
export async function makeBackup() {
  const entries = Object.entries(GROUPS).map(([f, keys]) => [`shared_prefs/${f}.xml`, toXml(keys, dsp.values)]);
  for (const folder of Object.keys(LIBRARIES))
    for (const f of await call('fs.list', { folder })) entries.push([`${folder}/${f.name}`, fromBase64((await call('fs.read', { folder, name: f.name, binary: true })).base64)]);
  entries.push(['metadata', describe({ min_version_code: '26', flavor: 'windows', is_backup: 'true', has_device_profiles: 'false' })]);
  return through(pack(entries), new CompressionStream('gzip'));
}
export const backupName = () => { const d = new Date(), p = (n) => String(n).padStart(2, '0'); return `jamesdsp_backup_${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())}_${p(d.getHours())}-${p(d.getMinutes())}.tar.gz`; };
export async function readBackup(bytes) {
  let files;
  try { files = unpack(bytes[0] === 0x1f && bytes[1] === 0x8b ? await through(bytes, new DecompressionStream('gzip')) : bytes); } catch { throw new Error(t('backup_restore_error_format')); }
  if (metadata(files).is_backup !== 'true') throw new Error(t('backup_restore_error_format'));
  return files;
}
export async function restoreBackup(files, clean) {
  if (clean)
    for (const folder of Object.keys(LIBRARIES))
      for (const f of await call('fs.list', { folder })) await call('fs.delete', { folder, name: f.name });
  const values = Object.fromEntries(PRESET_KEYS.map((k) => [k, DEFAULTS[k]]));
  let count = 0;
  for (const [path, data] of files) {
    const [folder, ...rest] = path.split('/'), name = safeName(rest.join('_'));
    if (folder === 'shared_prefs' && /^dsp_\w+\.xml$/.test(name)) fromXml(decoder.decode(data), values);
    else if (LIBRARIES[folder]?.some((e) => name.toLowerCase().endsWith(e))) { await call('fs.write', { folder, name, base64: toBase64(data), overwrite: true }); count++; }
  }
  dsp.setAll(values);
  return count;
}
