// Reads the parameters that a Liveprog script declares and changes their
// values inside its code, with the rules of the mobile app.
const LIST = /(\w+):(-?\d+\.?\d*)?<(-?\d+\.?\d*),(-?\d+\.?\d*),?(-?\d+\.?\d*)?\{([^}]*)\}>(.+)/;
const RANGE = /(\w+):(-?\d+\.?\d*)?<(-?\d+\.?\d*),(-?\d+\.?\d*),?(-?\d+\.?\d*)?>(.+)/;
const variable = (key) => new RegExp(`(?<![\\w.])${key}\\s*=\\s*(-?\\d+\\.?\\d*)\\s*;`, 'd');

export function parse(code) {
  const params = [];
  for (const line of code.split(/\r?\n/)) {
    const list = LIST.exec(line), m = list || RANGE.exec(line);
    if (!m) continue;
    const found = variable(m[1]).exec(code);
    const min = +m[3], max = +m[4];
    if (!found || !(min < max)) continue;
    const step = list ? 1 : +m[5] || 0.1;
    params.push({
      key: m[1], def: m[2] === undefined ? undefined : +m[2], min, max, step, text: (list ? m[7] : m[6]).trim(),
      options: list ? m[6].split(',').map((s) => s.trim()) : null, value: Math.min(max, Math.max(min, +found[1])),
      digits: Number.isInteger(step) ? 0 : Math.min(6, Math.max(2, (String(step).split('.')[1] || '').length)),
    });
  }
  return {
    params,
    description: /(?:^|\n)desc:([^\n]*)/.exec(code)?.[1].trim() || '',
    tags: /(?:^|\n)[\W/]*tags:([^\n]*)/.exec(code)?.[1].trim().split(/\s+/).filter(Boolean) || [],
  };
}
export function setValue(code, param, value) {
  const m = variable(param.key).exec(code);
  if (!m) return code;
  const [a, b] = m.indices[1];
  return code.slice(0, a) + Number(value).toFixed(param.digits) + code.slice(b);
}
