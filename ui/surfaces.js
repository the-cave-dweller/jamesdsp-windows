// Response curves, drawn as the mobile app draws them.
import { call, clamp, h, round } from './core.js';

const POINTS = 128;
export const pretty = (f) => (f < 1000 ? `${round(f, 1)}` : `${round(f / 1000, 1)}k`);

// Monotone cubic (Fritsch-Carlson): what the engine calls PCHIP. It draws
// the first frame while the engine works out the exact response.
export function pchip(xs, ys, at) {
  const n = xs.length, d = [], m = new Array(n).fill(0);
  for (let i = 0; i < n - 1; i++) d.push((ys[i + 1] - ys[i]) / (xs[i + 1] - xs[i]));
  for (let i = 1; i < n - 1; i++) {
    if (d[i - 1] * d[i] <= 0) continue;
    const a = xs[i + 1] - xs[i], b = xs[i] - xs[i - 1];
    m[i] = (3 * (a + b)) / ((2 * a + b) / d[i - 1] + (a + 2 * b) / d[i]);
  }
  let k = 0;
  return at.map((x) => {
    while (k < n - 2 && x > xs[k + 1]) k++;
    const w = xs[k + 1] - xs[k], u = clamp((x - xs[k]) / w, 0, 1), v = 1 - u;
    return (1 + 2 * u) * v * v * ys[k] + u * v * v * w * m[k] + u * u * (3 - 2 * u) * ys[k + 1] - u * u * v * w * m[k + 1];
  });
}

const luma = (c) => { const [r, g, b] = c.match(/[\d.]+/g).map(Number); return `${r},${g},${b}`; };
let probe;
function rgb(name) { // resolves color-mix() to numbers
  if (!probe) { probe = document.createElement('canvas'); probe.width = probe.height = 1; }
  const c = probe.getContext('2d', { willReadFrequently: true });
  const holder = document.createElement('i');
  holder.style.color = `var(${name})`;
  document.body.append(holder);
  c.clearRect(0, 0, 1, 1);
  c.fillStyle = getComputedStyle(holder).color;
  holder.remove();
  c.fillRect(0, 0, 1, 1);
  const [r, g, b, a] = c.getImageData(0, 0, 1, 1).data;
  return `rgba(${r},${g},${b},${a / 255})`;
}

const live = new Set();
export const redrawAll = () => { for (const s of live) { if (s.canvas.isConnected) s.recolour(); else live.delete(s); } };

// options: freqs, min, max, grid, knobs, curve(freqs, gains, at), onchange(i, gain),
// labels (which nodes get text), low/high (Hz)
export class Surface {
  constructor(options) {
    Object.assign(this, { min: -12, max: 12, grid: 3, low: 20, high: 20000, step: 0.1, digits: 1 }, options);
    this.canvas = h('canvas', { class: 'surface', style: { height: `${options.height || 300}px` } });
    this.at = Array.from({ length: POINTS }, (_, i) => this.low * (this.high / this.low) ** (i / (POINTS - 1)));
    this.gains = [];
    this.freqs = options.freqs || [];
    this.response = new Array(POINTS).fill(0);
    this.selected = 0;
    this.asked = 0;
    new ResizeObserver(() => this.draw()).observe(this.canvas);
    live.add(this);
    if (this.knobs) this.interact();
  }
  recolour() { this.colours = null; this.draw(); }
  x(f) { return (Math.log(f / this.low) / Math.log(this.high / this.low)) * this.width; }
  y(db) { return (1 - (db - this.min) / (this.max - this.min)) * this.height; }

  set(gains, freqs) {
    this.gains = gains;
    if (freqs) this.freqs = freqs;
    const guess = this.quick?.(this.freqs, gains, this.at);
    if (guess) this.response = guess;
    this.draw();
    if (this.exact) {
      const ask = ++this.asked;
      this.exact(this.freqs, gains, this.at).then((r) => { if (r && ask === this.asked) { this.response = r; this.draw(); } }, () => {});
    }
  }
  draw() {
    if (!this.queued) { this.queued = true; requestAnimationFrame(() => { this.queued = false; this.paint(); }); }
  }
  paint() {
    const { canvas } = this, scale = devicePixelRatio || 1;
    this.width = canvas.clientWidth;
    this.height = canvas.clientHeight;
    if (!this.width || !this.height) return;
    if (canvas.width !== Math.round(this.width * scale) || canvas.height !== Math.round(this.height * scale)) {
      canvas.width = Math.round(this.width * scale);
      canvas.height = Math.round(this.height * scale);
    }
    this.colours ||= { accent: rgb('--primary'), grid: rgb('--grid'), text: rgb('--on-surface') };
    const { accent, grid, text } = this.colours, g = canvas.getContext('2d');
    g.setTransform(scale, 0, 0, scale, 0, 0);
    g.clearRect(0, 0, this.width, this.height);

    g.strokeStyle = grid;
    for (let db = this.min + this.grid; db < this.max - this.grid / 2; db += this.grid) {
      g.lineWidth = Math.abs(db) < 1e-6 ? 2.5 : 1.4;
      g.beginPath();
      g.moveTo(0, this.y(db));
      g.lineTo(this.width, this.y(db));
      g.stroke();
    }
    g.lineWidth = 1.4;
    g.beginPath();
    this.freqs.forEach((f, i) => { const x = this.x(f); g.moveTo(x, this.height); g.lineTo(x, clamp(this.y(this.gains[i] ?? 0), 0, this.height)); });
    g.stroke();

    const line = new Path2D();
    this.at.forEach((f, i) => line[i ? 'lineTo' : 'moveTo'](this.x(f), this.y(this.response[i])));
    const area = new Path2D(line);
    area.lineTo(this.width, this.height);
    area.lineTo(0, this.height);
    area.closePath();
    const fade = g.createLinearGradient(0, 0, 0, this.height), base = luma(accent);
    fade.addColorStop(0, `rgba(${base},.75)`);
    fade.addColorStop(1, `rgba(${base},0)`);
    g.fillStyle = fade;
    g.fill(area);
    g.strokeStyle = accent;
    g.lineWidth = 3;
    g.lineJoin = 'round';
    g.stroke(line);

    if (this.knobs) {
      this.freqs.forEach((f, i) => {
        g.beginPath();
        g.arc(this.x(f), this.y(this.gains[i]), 6, 0, 7);
        g.fillStyle = accent;
        g.fill();
        if (i === this.selected && document.activeElement === canvas) { g.strokeStyle = text; g.lineWidth = 2; g.stroke(); }
      });
    }
    g.fillStyle = text;
    g.font = `11px ${getComputedStyle(document.body).fontFamily}`;
    g.textAlign = 'center';
    let free = -Infinity;
    this.freqs.forEach((f, i) => {
      const x = clamp(this.x(f), 12, this.width - 14);
      const top = (this.gains[i] ?? 0).toFixed(this.digits), half = Math.max(g.measureText(top).width, g.measureText(pretty(f)).width) / 2;
      if (x - half < free + 5) return; // no room for this one
      free = x + half;
      g.fillText(top, x, 15);
      g.fillText(pretty(f), x, this.height - 6);
    });
  }

  interact() {
    const { canvas } = this;
    canvas.tabIndex = 0;
    canvas.setAttribute('role', 'slider');
    const say = () => {
      canvas.setAttribute('aria-label', `${pretty(this.freqs[this.selected])} Hz`);
      canvas.setAttribute('aria-valuemin', this.min);
      canvas.setAttribute('aria-valuemax', this.max);
      canvas.setAttribute('aria-valuenow', this.gains[this.selected]);
    };
    const put = (i, v) => { this.selected = i; this.onchange(i, clamp(round(Math.round(v / this.step) * this.step, 2), this.min, this.max)); say(); };
    const near = (px) => this.freqs.reduce((best, f, i) => (Math.abs(this.x(f) - px) < Math.abs(this.x(this.freqs[best]) - px) ? i : best), 0);
    const move = (e) => { const r = canvas.getBoundingClientRect(); put(this.held, this.max - ((e.clientY - r.top) / r.height) * (this.max - this.min)); };
    canvas.addEventListener('pointerdown', (e) => {
      if (e.button) return;
      canvas.setPointerCapture(e.pointerId);
      this.held = near(e.clientX - canvas.getBoundingClientRect().left);
      move(e);
    });
    canvas.addEventListener('pointermove', (e) => { if (this.held !== undefined) move(e); });
    for (const n of ['pointerup', 'pointercancel']) canvas.addEventListener(n, () => { this.held = undefined; });
    canvas.addEventListener('dblclick', (e) => put(near(e.offsetX), 0));
    canvas.addEventListener('wheel', (e) => {
      e.preventDefault();
      const i = near(e.offsetX);
      put(i, this.gains[i] - Math.sign(e.deltaY) * this.step * 5);
    }, { passive: false });
    canvas.addEventListener('keydown', (e) => {
      const side = { ArrowLeft: -1, ArrowRight: 1 }[e.key], up = { ArrowUp: 1, ArrowDown: -1, PageUp: 10, PageDown: -10 }[e.key];
      if (side) this.selected = clamp(this.selected + side, 0, this.freqs.length - 1);
      else if (up) put(this.selected, this.gains[this.selected] + up * this.step * (e.shiftKey ? 5 : 1));
      else if (e.key === 'Home') put(this.selected, 0);
      else return;
      e.preventDefault();
      say();
      this.draw();
    });
    for (const n of ['focus', 'blur']) canvas.addEventListener(n, () => this.draw());
  }
}

const padded = (f, g) => [[0, ...f, 24000], [g[0], ...g, g.at(-1)]];
export const bandCurves = (kind, type) => ({
  quick: (f, g, at) => pchip(...padded(f, g), at),
  exact: (f, g, at) => call('curve', { kind, type: type?.() ?? 0, freqs: f, gains: g, at }),
});

// Straight lines between nodes on a logarithmic axis.
export function nodesCurve(f, g, at) {
  if (!f.length) return at.map(() => 0);
  let k = 0;
  return at.map((x) => {
    while (k < f.length - 2 && x > f[k + 1]) k++;
    if (f.length === 1 || x <= f[0]) return g[0];
    if (x >= f.at(-1)) return g.at(-1);
    return g[k] + ((g[k + 1] - g[k]) * Math.log(x / f[k])) / Math.log(f[k + 1] / f[k]);
  });
}

// Magnitude of one parametric band, the same formulas as the engine
// (Audio EQ Cookbook at 48 kHz). type: 0 peaking, 1 low shelf, 2 high shelf.
export function bandDb(b, f) {
  const A = 10 ** (b.gain / 40), w0 = (2 * Math.PI * b.freq) / 48000, c = Math.cos(w0), al = Math.sin(w0) / (2 * b.q), r = 2 * Math.sqrt(A) * al;
  let n, d;
  if (b.type === 1) {
    n = [A * (A + 1 - (A - 1) * c + r), 2 * A * (A - 1 - (A + 1) * c), A * (A + 1 - (A - 1) * c - r)];
    d = [A + 1 + (A - 1) * c + r, -2 * (A - 1 + (A + 1) * c), A + 1 + (A - 1) * c - r];
  } else if (b.type === 2) {
    n = [A * (A + 1 + (A - 1) * c + r), -2 * A * (A - 1 + (A + 1) * c), A * (A + 1 + (A - 1) * c - r)];
    d = [A + 1 - (A - 1) * c + r, 2 * (A - 1 - (A + 1) * c), A + 1 - (A - 1) * c - r];
  } else {
    n = [1 + al * A, -2 * c, 1 - al * A];
    d = [1 + al / A, -2 * c, 1 - al / A];
  }
  const w = (2 * Math.PI * f) / 48000, p = (k) => (k[0] + k[1] * Math.cos(w) + k[2] * Math.cos(2 * w)) ** 2 + (k[1] * Math.sin(w) + k[2] * Math.sin(2 * w)) ** 2;
  return 10 * Math.log10(p(n) / p(d));
}
