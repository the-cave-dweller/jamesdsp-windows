// The cards of the main screen, in the order of the mobile app.
import { EQ_PRESETS } from './generated.js';
import { app, call, card, choose, clamp, closeDialog, dialog, dsp, h, icon, listRow, on, prompt, round, row, sliderRow, state, t } from './core.js';
import { fileRow, openLibrary, stem } from './library.js';
import { geqSurface, openGraphic, openParametric, parseGeq, parsePeq, peqSurface } from './equalizers.js';
import { activeScript, openEditor, openParams, readScript } from './liveprog.js';
import { parse } from './script.js';
import { Surface, bandCurves } from './surfaces.js';

const options = (names, values) => names.map((n, i) => [String(values ? values[i] : i), t(n)]);

// "f1;f2;...;g1;g2;..." as the engine and the mobile app write it.
function readBands(key, count) {
  const v = dsp.get(key).split(';').map(Number);
  const ok = v.length === count * 2 && v.every(Number.isFinite), d = dsp.defaults[key].split(';').map(Number);
  return { freqs: (ok ? v : d).slice(0, count), gains: (ok ? v : d).slice(count) };
}
const writeBands = (freqs, gains) => [...freqs.map((f) => f.toFixed(1)), ...gains.map((g) => String(round(g, 2)))].join(';');

function bandPreference({ key, count, title, limits, curves, watch = [], presets }) {
  const small = new Surface({ ...limits, ...curves });
  const node = h('button', { class: 'surface-button', 'aria-label': title, title }, small.canvas);
  dsp.bind(node, [key, ...watch], () => { const b = readBands(key, count); small.set(b.gains, b.freqs); });
  node.addEventListener('click', async () => {
    const before = dsp.get(key), { freqs, gains } = readBands(key, count);
    const chips = presets && h('div', { class: 'chips', style: { padding: '10px 24px 4px' } }, Object.entries(presets).map(([name, values]) => h('button', { class: 'chip round', onclick: (e) => put(values, e.currentTarget) }, t(name))));
    const mark = () => { if (chips) [...chips.children].forEach((c, i) => c.classList.toggle('on', Object.values(presets)[i].every((v, j) => Math.abs(v - gains[j]) < 0.051))); };
    const save = () => { big.set([...gains]); dsp.set(key, writeBands(freqs, gains)); mark(); }; // heard while it moves
    const put = (values) => { values.forEach((v, i) => { gains[i] = v; }); save(); };
    const big = new Surface({ ...limits, ...curves, knobs: true, height: clamp(innerHeight - 330, 220, 460), onchange: (i, v) => { gains[i] = v; save(); } });
    big.set(gains, freqs);
    mark();
    if (chips) chips.addEventListener('wheel', (e) => { if (e.deltaY) { e.preventDefault(); chips.scrollLeft += e.deltaY; } }, { passive: false });
    const kept = await dialog({ title, wide: true, body: h('div', {}, h('div', { style: { padding: '0 4px' } }, big.canvas), chips), buttons: [
      !presets && [t('geq_reset'), () => { put(gains.map(() => 0)); return false; }, 'left'], [t('win_cancel'), () => null], [t('win_ok'), true]].filter(Boolean) });
    if (kept !== true) dsp.set(key, before);
  });
  return node;
}

const EQ_ORDER = [4, 6, 8, 10, 12];
const eqCurves = {
  quick: bandCurves('fir').quick,
  exact: (freqs, gains, at) => { const type = dsp.num('eq_filter_type'); return call('curve', { kind: type ? 'iir' : 'fir', type: type ? EQ_ORDER[type - 1] : dsp.num('eq_interpolation'), freqs, gains, at }); },
};

function convolverRows() {
  const map = () => { try { return JSON.parse(dsp.get('convolver_sample_rate_files') || '{}'); } catch { return {}; } };
  const khz = (r) => String(r / 1000), rates = row({ title: t('convolver_sample_rate_files'), summary: ' ', onclick: async () => {
    const known = [...new Set([44100, 48000, 88200, 96000, 176400, 192000, ...Object.keys(map()).map(Number), state.audio?.rate].filter((r) => r > 0 && r <= 192000))].sort((a, b) => a - b);
    const rate = await choose(t('convolver_sample_rate_files'), known.map((r) => [r, t('convolver_sample_rate_label', khz(r), map()[r] ? stem(map()[r]) : t('convolver_sample_rate_unassigned'))]), state.audio?.rate);
    if (!rate) return;
    const f = await openLibrary('Convolver', { current: map()[rate] || '', none: true, title: t('convolver_sample_rate_select_file', khz(rate)) });
    if (f === undefined) return;
    const m = map();
    if (f) m[rate] = f; else delete m[rate];
    dsp.set('convolver_sample_rate_files', JSON.stringify(m));
  } });
  dsp.bind(rates, ['convolver_sample_rate_files'], () => { const n = Object.keys(map()).length; rates.setSummary(n ? t('convolver_sample_rate_files_count', n) : t('convolver_sample_rate_files_summary')); });
  const now = row({ title: t('convolver_processing_rate'), summary: ' ' });
  const status = () => {
    const rate = state.audio?.rate, file = map()[rate] || dsp.get('convolver_file');
    now.setSummary(state.audio?.active && rate ? t('convolver_processing_rate_status', khz(rate), file ? stem(file) : t('convolver_sample_rate_no_file')) : t('convolver_sample_rate_processing_inactive'));
  };
  dsp.bind(now, ['convolver_sample_rate_files', 'convolver_file', 'convolver_enable'], status);
  on('audio', status);
  const advanced = row({ title: t('convolver_advanced_editing'), summary: ' ', onclick: async () => {
    const v = await prompt(t('convolver_advanced_editing'), dsp.get('convolver_adv_imp'), { hint: '-80;-100;0;0;0;0', check: (s) => (s.split(';').length === 6 && s.split(';').every((n) => /^\s*-?\d+\s*$/.test(n)) ? '' : t('message_convolver_advimp_invalid')) });
    if (v !== undefined) dsp.set('convolver_adv_imp', v);
  } });
  dsp.bind(advanced, ['convolver_adv_imp'], () => advanced.setSummary(dsp.get('convolver_adv_imp')));
  return [fileRow('Convolver', 'convolver_file', t('convolver_impulse')), rates, now,
    listRow(dsp, 'convolver_mode', { title: t('convolver_convolution_mode'), options: options(['convolver_convolution_mode_original', 'convolver_convolution_mode_shrink', 'convolver_convolution_mode_minimum_phase_shrink']) }), advanced];
}

function liveprogRows() {
  const params = row({ title: t('liveprog_additional_params'), summary: ' ', onclick: openParams });
  const edit = row({ title: t('liveprog_edit_header'), summary: t('liveprog_edit'), onclick: () => openEditor(activeScript()) });
  const update = async () => {
    const name = activeScript(), enable = (node, v) => { node.classList.toggle('disabled', !v); node.disabled = !v; };
    let text = '';
    if (name) { try { text = await readScript(name); } catch { text = null; } }
    if (name !== activeScript()) return;
    const count = text ? parse(text).params.length : 0;
    enable(params, count > 0);
    enable(edit, !!name && text !== null);
    params.setSummary(!name ? t('liveprog_no_script_selected') : text === null ? t('liveprog_not_found') : count ? t(count === 1 ? 'win_one_parameter' : 'win_parameters', count) : t('liveprog_additional_params_not_supported'));
  };
  dsp.bind(params, ['liveprog_file'], update);
  on('files', (d) => { if (d.folder === 'Liveprog') update(); });
  return [fileRow('Liveprog', 'liveprog_file', t('liveprog_file')), params, edit];
}

function previewRow(surface, keys, open, title, read) {
  const node = h('button', { class: 'surface-button', title, 'aria-label': title, onclick: open }, surface.canvas);
  return dsp.bind(node, keys, () => read(surface));
}

export function cards() {
  const symbols = [];
  const make = (o) => { const symbol = icon(o.icon); symbols.push(symbol); return card({ ...o, title: t(o.title), symbol }); };
  const all = [
    make({ title: 'output_control_header', icon: 'volume_up', quiet: true, body: [
      sliderRow(dsp, 'limiter_threshold', { title: t('output_limiter_threshold'), min: -60, max: -0.1, unit: 'dB' }),
      sliderRow(dsp, 'limiter_release', { title: t('output_limiter_release'), min: 1.5, max: 500, unit: 'ms' }),
      sliderRow(dsp, 'output_postgain', { title: t('output_control_postgain'), min: -15, max: 15, unit: 'dB' })] }),
    make({ title: 'compander_enable', icon: 'arrow_collapse', enable: 'compander_enable', body: [
      sliderRow(dsp, 'compander_timeconstant', { title: t('compander_timeconstant'), min: 0.06, max: 0.3, unit: 's' }),
      granularity(),
      listRow(dsp, 'compander_tftransforms', { title: t('compander_tftransforms'), options: options(['compander_tftransforms_stft', 'compander_tftransforms_continuous_wavelet', 'compander_tftransforms_undersampling', 'compander_tftransforms_time_domain']) }),
      bandPreference({ key: 'compander_response', count: 7, title: t('compander_enable'), limits: { min: -1.2, max: 1.2, grid: 0.2, step: 0.01, digits: 2, low: 40, high: 20000 }, curves: bandCurves('comp') })] }),
    make({ title: 'bass_enable', icon: 'speaker', enable: 'bass_enable', body: [sliderRow(dsp, 'bass_max_gain', { title: t('bass_max_gain'), min: 3, max: 15, unit: 'dB' })] }),
    make({ title: 'eq_enable', icon: 'equalizer', enable: 'eq_enable', body: [
      listRow(dsp, 'eq_filter_type', { title: t('eq_filter_type'), options: options(['eq_filter_type_fir_minimum', 'eq_filter_type_iir_4_order', 'eq_filter_type_iir_6_order', 'eq_filter_type_iir_8_order', 'eq_filter_type_iir_10_order', 'eq_filter_type_iir_12_order']) }),
      interpolator(),
      bandPreference({ key: 'eq_bands', count: 15, title: t('eq_enable'), limits: { min: -12, max: 12, grid: 3, step: 0.1, low: 20, high: 20000 }, curves: eqCurves, watch: ['eq_filter_type', 'eq_interpolation'], presets: EQ_PRESETS })] }),
    make({ title: 'peq_enable', icon: 'equalizer', enable: 'peq_enable', body: previewRow(peqSurface(220), ['peq_bands', 'peq_preamp'], openParametric, t('peq_bands'), (s) => s.show(parsePeq(dsp.get('peq_bands')), dsp.num('peq_preamp'))) }),
    make({ title: 'geq_enable', icon: 'chart_timeline_variant', enable: 'geq_enable', body: previewRow(geqSurface(220), ['geq_nodes'], openGraphic, t('geq_nodes'), (s) => s.show(parseGeq(dsp.get('geq_nodes')))) }),
    make({ title: 'ddc_enable', icon: 'sine_wave', enable: 'ddc_enable', body: fileRow('DDC', 'ddc_file', t('ddc_file')) }),
    make({ title: 'convolver_enable', icon: 'waveform', enable: 'convolver_enable', body: convolverRows() }),
    make({ title: 'liveprog_enable', icon: 'code_tags', enable: 'liveprog_enable', body: liveprogRows() }),
    make({ title: 'tube_enable', icon: 'led_outline', enable: 'tube_enable', body: sliderRow(dsp, 'tube_drive', { title: t('tube_drive'), min: -3, max: 12, unit: 'dB' }) }),
    make({ title: 'stereowide_enable', icon: 'cone', enable: 'stereowide_enable', body: wideness() }),
    make({ title: 'crossfeed_enable', icon: 'image_filter_tilt_shift', enable: 'bs2b_crossfeed_enable', body: listRow(dsp, 'bs2b_crossfeed_mode', { title: t('crossfeed_preset'), options: options(['crossfeed_preset_bs2b_weak', 'crossfeed_preset_bs2b_strong', 'crossfeed_preset_out_of_head', 'crossfeed_preset_surround1', 'crossfeed_preset_surround2', 'crossfeed_preset_realistic_surround']) }) }),
    make({ title: 'reverb_enable', icon: 'cube_outline', enable: 'reverb_enable', body: listRow(dsp, 'reverb_preset', { title: t('reverb_room_type'), options: options(['reverb_preset_default', 'reverb_preset_small_hall1', 'reverb_preset_small_hall2', 'reverb_preset_medium_hall2', 'reverb_preset_large_hall1', 'reverb_preset_small_room1', 'reverb_preset_small_room2', 'reverb_preset_medium_room1', 'reverb_preset_large_room1', 'reverb_preset_plate_high', 'reverb_preset_plate_low', 'reverb_preset_long_reverb1', 'reverb_preset_long_reverb2'], [0, 1, 2, 4, 5, 7, 8, 9, 11, 15, 16, 17, 18]) }) }),
  ];
  const holder = h('div', { class: 'cards' }, all);
  return app.bind(holder, ['show_icons'], () => { for (const s of symbols) s.style.display = app.bool('show_icons') ? '' : 'none'; });
}

// The interpolator only acts on the FIR filter.
function interpolator() {
  const node = listRow(dsp, 'eq_interpolation', { title: t('eq_interpolator'), options: options(['eq_interpolator_chip', 'eq_interpolator_mha']) });
  return dsp.bind(node, ['eq_filter_type'], () => { const fir = dsp.get('eq_filter_type') === '0'; node.classList.toggle('disabled', !fir); node.disabled = !fir; node.title = fir ? '' : t('win_only_fir'); });
}
function granularity() {
  const names = ['very_low', 'low', 'medium', 'high', 'extreme'].map((n) => t(`compander_granularity_${n}`)), node = sliderRow(dsp, 'compander_granularity', { title: t('compander_granularity'), min: 0, max: 4, digits: 0 }), value = node.querySelector('.value');
  return dsp.bind(node, ['compander_granularity'], () => { value.textContent = names[clamp(Math.round(dsp.num('compander_granularity')), 0, 4)]; });
}
function wideness() {
  const node = sliderRow(dsp, 'stereowide_mode', { title: t('stereowide_level'), min: 30, max: 75, digits: 0 }), value = node.querySelector('.value');
  return dsp.bind(node, ['stereowide_mode'], () => {
    const v = dsp.num('stereowide_mode');
    value.textContent = t(v >= 49 && v <= 51 ? 'stereowide_level_none' : v >= 60 ? 'stereowide_level_very_wide' : v > 51 ? 'stereowide_level_wide' : v <= 40 ? 'stereowide_level_very_narrow' : 'stereowide_level_narrow');
    value.title = String(v);
  });
}
