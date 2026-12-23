// The file lists: impulse responses, DDC files, scripts and presets.
import { LIBRARIES, applyPreset, fromBase64, makePreset, safeName, toBase64 } from './archive.js';
import { call, closeDialog, confirm, dialog, dsp, h, icon, inform, menu, on, prompt, row, t, toast } from './core.js';
import { openEditor } from './liveprog.js';

export const stem = (name) => name.split('/').pop().replace(/\.[^.]+$/, '');
const extension = (name) => (/\.[^.]+$/.exec(name) || [''])[0].toLowerCase();
const KEYS = { Convolver: 'convolver_file', DDC: 'ddc_file', Liveprog: 'liveprog_file' };
const TITLES = { Convolver: 'convolver_impulse', DDC: 'ddc_file', Liveprog: 'liveprog_file', Presets: 'action_presets' };

export async function savePreset(name, overwrite) {
  await call('fs.write', { folder: 'Presets', name: `${name}.tar`, base64: toBase64(await makePreset()), overwrite });
}
export async function loadPreset(name) {
  try {
    await applyPreset(fromBase64((await call('fs.read', { folder: 'Presets', name, binary: true })).base64));
    toast(t('filelibrary_preset_loaded', stem(name)));
    return true;
  } catch (e) {
    await inform(t('filelibrary_corrupted_title'), e.message || t('filelibrary_preset_load_failed', stem(name)));
    return false;
  }
}
async function newPreset() {
  const name = await prompt(t('filelibrary_context_new_preset_long'), '', { hint: t('filelibrary_new_file_name'), check: (s) => (safeName(s) ? '' : t('win_name_needed')) });
  if (name === undefined) return;
  const file = safeName(name), exists = (await call('fs.list', { folder: 'Presets' })).some((f) => f.name.toLowerCase() === `${file}.tar`.toLowerCase());
  if (exists && !(await confirm(t('filelibrary_file_exists'), t('win_overwrite_preset', file)))) return;
  try { await savePreset(file, true); toast(t(exists ? 'filelibrary_preset_overwritten' : 'filelibrary_preset_created', file)); } catch (e) { toast(`${t('filelibrary_preset_save_failed')}: ${e.message}`); }
}
const SCRIPT = 'desc: \n\n@init\n\n@sample\n';
async function newScript() {
  const name = await prompt(t('win_new_script'), '', { hint: t('filelibrary_new_file_name'), check: (s) => (safeName(s) ? '' : t('win_name_needed')) });
  if (name === undefined) return undefined;
  const file = `${safeName(name).replace(/\.eel$/i, '')}.eel`;
  try { await call('fs.write', { folder: 'Liveprog', name: file, text: SCRIPT.replace('desc: ', `desc: ${stem(file)}`) }); } catch (e) { toast(e.message); return undefined; }
  return file;
}

// Resolves with the chosen file, null for "none", undefined when dismissed.
export async function openLibrary(folder, { current = '', none = false, title } = {}) {
  let result;
  const presets = folder === 'Presets', list = h('div'), search = h('input', { type: 'search', placeholder: t('app_list_search'), 'aria-label': t('app_list_search'), spellcheck: false });
  const searching = h('div', { class: 'search' }, search);
  let files = [];
  const refresh = async () => { files = await call('fs.list', { folder }); show(); };
  const show = () => {
    const wanted = search.value.toLowerCase(), found = files.filter((f) => f.name.toLowerCase().includes(wanted));
    searching.hidden = files.length < 8;
    list.replaceChildren(
      none && !wanted ? item(null) : '',
      ...found.map(item),
      ...(found.length || none ? [] : [h('div', { class: 'empty' }, files.length ? t('autoeq_no_results') : presets ? t('filelibrary_no_presets') : t('win_empty_folder'))]),
    );
  };
  const pick = async (f) => {
    if (presets) { if (await loadPreset(f.name)) closeDialog(list); return; }
    result = f ? `${folder}/${f.name}` : null;
    closeDialog(list);
  };
  const item = (f) => {
    const chosen = f ? current === `${folder}/${f.name}` : !current;
    const more = f && h('button', { class: 'icon-button', title: t('win_more'), 'aria-label': `${t('win_more')}: ${stem(f.name)}`, onclick: (e) => { e.stopPropagation(); options(f, e.currentTarget); } }, icon('more_vert'));
    return h('div', { style: { display: 'flex', 'align-items': 'center', 'padding-inline-end': '12px' }, oncontextmenu: (e) => { if (f) { e.preventDefault(); options(f, e); } } },
      h('button', { class: 'row', role: presets ? undefined : 'radio', 'aria-checked': presets ? undefined : String(chosen), style: { 'min-height': '52px', 'padding-inline-start': '24px' }, onclick: () => pick(f) },
        !presets && h('span', { class: 'radio' }), h('div', { class: 'text' }, h('div', { class: 'title' }, f ? stem(f.name) : t('win_none')))), more);
  };
  const options = (f, anchor) => {
    const name = stem(f.name), ext = extension(f.name), path = `${folder}/${f.name}`;
    const rename = async (label, method, done) => {
      const to = await prompt(label, name, { hint: t('filelibrary_new_file_name'), check: (s) => (!safeName(s) ? t('win_name_needed') : files.some((o) => o !== f && o.name.toLowerCase() === (safeName(s) + ext).toLowerCase()) ? t('filelibrary_file_exists') : '') });
      if (to === undefined || safeName(to) === name) return;
      try {
        await call(method, { folder, name: f.name, to: safeName(to) + ext });
        if (method === 'fs.rename') follow(path, `${folder}/${safeName(to)}${ext}`);
        done?.(safeName(to));
      } catch (e) { toast(e.message); }
      refresh();
    };
    menu(anchor, [
      presets && [t('filelibrary_context_load'), () => pick(f), 'check'],
      folder === 'Liveprog' && [t('filelibrary_context_edit'), () => { closeDialog(list); openEditor(f.name); }, 'edit'],
      presets && [t('filelibrary_context_overwrite'), async () => {
        if (!(await confirm(t('win_overwrite_title'), t('win_overwrite_preset', name)))) return;
        try { await savePreset(name, true); toast(t('filelibrary_preset_overwritten', name)); } catch (e) { toast(e.message); }
      }, 'save'],
      [t('filelibrary_context_rename'), () => rename(t('filelibrary_context_rename'), 'fs.rename', (n) => toast(t('filelibrary_renamed', n))), 'edit'],
      [t('filelibrary_context_duplicate'), () => rename(t('filelibrary_context_duplicate'), 'fs.copy'), 'add'],
      [t('win_save_copy'), () => call('fs.export', { folder, name: f.name }).catch((e) => toast(e.message)), 'launch'],
      [t('filelibrary_context_delete'), async () => {
        if (!(await confirm(t('win_delete_title'), t('win_delete_file', name)))) return;
        try { await call('fs.delete', { folder, name: f.name }); follow(path, ''); if (current === path) current = ''; toast(t('filelibrary_deleted', name)); } catch (e) { toast(e.message); }
        refresh();
      }, 'delete'],
    ]);
  };
  const follow = (from, to) => { if (KEYS[folder] && dsp.get(KEYS[folder]) === from) dsp.set(KEYS[folder], to); if (current === from) current = to; };
  const importing = async () => {
    try {
      const { added, refused } = await call('fs.import', { folder, extensions: LIBRARIES[folder] });
      if (refused?.length) inform(t('filelibrary_unsupported_format_title'), refused.join('\n'));
      if (added?.length) { await refresh(); toast(t('win_imported', added.length)); }
    } catch (e) { toast(e.message); }
    return false;
  };
  const stop = on('files', (d) => { if (d.folder === folder) refresh(); });
  await refresh();
  const adding = async (e) => {
    if (presets) menu(e, [[t('filelibrary_context_new_preset'), async () => { await newPreset(); refresh(); }, 'add'], [t('action_import'), importing, 'download']]);
    else menu(e, [[t('win_new_script'), async () => { const f = await newScript(); if (f) { closeDialog(list); openEditor(f); } }, 'add'], [t('action_import'), importing, 'download']]);
  };
  const shown = dialog({
    title: title || t(TITLES[folder]), wide: true, body: h('div', {}, searching, h('div', { role: presets ? undefined : 'radiogroup' }, list)), onclose: stop,
    buttons: [[t('win_open_folder'), async () => { call('fs.openFolder', { folder }); return false; }, 'left'], presets || folder === 'Liveprog' ? [t('add'), () => false, 'adding'] : [t('action_import'), importing], [t('close'), () => null]],
  });
  search.addEventListener('input', show);
  list.closest('.dialog').querySelector('.adding')?.addEventListener('click', (e) => adding(e.currentTarget));
  await shown;
  return result;
}

export function fileRow(folder, key, title) {
  const node = row({ title, summary: ' ', onclick: async () => { const f = await openLibrary(folder, { current: dsp.get(key), none: true }); if (f !== undefined) dsp.set(key, f || ''); } });
  return dsp.bind(node, [key], () => node.setSummary(dsp.get(key) ? stem(dsp.get(key)) : t('filelibrary_no_file_selected')));
}
