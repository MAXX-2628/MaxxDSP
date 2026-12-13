// Generates the MaxxDSP logo: SVGs, PNGs and an ICO. No dependencies. Usage: node make-logo.mjs <outDir>  (the files in this folder came from: node make-logo.mjs .)
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';

const out = process.argv[2];
fs.mkdirSync(out, { recursive: true });

const INK = [0x15, 0x17, 0x1a], PAPER = [0xec, 0xe7, 0xdb], RED = [0xe4, 0x57, 0x2e];
const hex = (c) => '#' + c.map((v) => v.toString(16).padStart(2, '0')).join('');

// The M as a centre line whose weight grows left to right: thin stem, diagonals that thicken, heavy stem.
// Units are a 100 x 100 box. `thin` is the weight of the left stem (raised for tiny icon sizes).
function mPolygon(thin) {
  const heavy = 14;
  const mid = (thin + heavy) / 2 + 0.5;
  const P = [[20, 86], [20, 14], [50, 64], [80, 14], [80, 86]];
  const W = [thin, thin, mid, heavy, heavy];
  const norm = (a, b) => { const dx = b[0] - a[0], dy = b[1] - a[1], l = Math.hypot(dx, dy); return [-dy / l, dx / l]; };
  const left = [], right = [];
  for (let i = 0; i < P.length; i++) {
    let n;
    if (i === 0) n = norm(P[0], P[1]);
    else if (i === P.length - 1) n = norm(P[i - 1], P[i]);
    else {
      const n1 = norm(P[i - 1], P[i]), n2 = norm(P[i], P[i + 1]);
      const sx = n1[0] + n2[0], sy = n1[1] + n2[1], sl = Math.hypot(sx, sy);
      const m = [sx / sl, sy / sl];
      const k = 1 / (m[0] * n1[0] + m[1] * n1[1]);   // miter length factor
      n = [m[0] * k, m[1] * k];
    }
    left.push([P[i][0] + (n[0] * W[i]) / 2, P[i][1] + (n[1] * W[i]) / 2]);
    right.push([P[i][0] - (n[0] * W[i]) / 2, P[i][1] - (n[1] * W[i]) / 2]);
  }
  return [...left, ...right.reverse()];
}

// Sutherland-Hodgman against one half-plane: keep points where f(p) >= 0.
function clip(poly, f) {
  const res = [];
  for (let i = 0; i < poly.length; i++) {
    const a = poly[i], b = poly[(i + 1) % poly.length], fa = f(a), fb = f(b);
    if (fa >= 0) res.push(a);
    if ((fa >= 0) !== (fb >= 0)) { const t = fa / (fa - fb); res.push([a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t]); }
  }
  return res;
}

function halves(thin) {
  const whole = clip(clip(mPolygon(thin), (p) => p[1] - 14), (p) => 86 - p[1]);   // flat top and bottom
  return { lightHalf: clip(whole, (p) => 50 - p[0]), heavyHalf: clip(whole, (p) => p[0] - 50) };
}

const pts = (poly) => poly.map((p) => p.map((v) => +v.toFixed(2)).join(',')).join(' ');

function svg({ tile, light, dark }) {
  const { lightHalf, heavyHalf } = halves(4.5);
  return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100" role="img" aria-label="MaxxDSP">
${tile ? `  <rect width="100" height="100" rx="18" fill="${hex(INK)}"/>\n` : ''}  <polygon points="${pts(lightHalf)}" fill="${hex(light)}"/>
  <polygon points="${pts(heavyHalf)}" fill="${hex(RED)}"/>
</svg>
`;
}

fs.writeFileSync(path.join(out, 'maxxdsp-logo.svg'), svg({ tile: true, light: PAPER }));
fs.writeFileSync(path.join(out, 'maxxdsp-logo-on-light.svg'), svg({ tile: false, light: INK }));

// ---- raster ----
function inPoly(poly, x, y) {
  let c = false;
  for (let i = 0, j = poly.length - 1; i < poly.length; j = i++) {
    const [xi, yi] = poly[i], [xj, yj] = poly[j];
    if ((yi > y) !== (yj > y) && x < ((xj - xi) * (y - yi)) / (yj - yi) + xi) c = !c;
  }
  return c;
}
function inTile(x, y) {   // rounded square, radius 18
  const r = 18, cx = Math.min(Math.max(x, r), 100 - r), cy = Math.min(Math.max(y, r), 100 - r);
  return x >= 0 && x <= 100 && y >= 0 && y <= 100 && Math.hypot(x - cx, y - cy) <= r;
}

function render(size) {
  // The thin stem must stay at least ~1.4 px wide, or it disappears in a 16 px icon.
  const thin = Math.max(4.5, (1.4 * 100) / size);
  const { lightHalf, heavyHalf } = halves(thin);
  const N = size >= 128 ? 3 : 6;   // samples per axis
  const rgba = Buffer.alloc(size * size * 4);
  for (let py = 0; py < size; py++) {
    for (let px = 0; px < size; px++) {
      let t = 0, l = 0, h = 0;
      for (let sy = 0; sy < N; sy++) for (let sx = 0; sx < N; sx++) {
        const x = ((px + (sx + 0.5) / N) * 100) / size, y = ((py + (sy + 0.5) / N) * 100) / size;
        if (!inTile(x, y)) continue;
        t++;
        if (inPoly(lightHalf, x, y)) l++;
        else if (inPoly(heavyHalf, x, y)) h++;
      }
      const o = (py * size + px) * 4, total = N * N;
      if (t === 0) continue;
      const wl = l / t, wh = h / t, wi = 1 - wl - wh;
      for (let k = 0; k < 3; k++) rgba[o + k] = Math.round(INK[k] * wi + PAPER[k] * wl + RED[k] * wh);
      rgba[o + 3] = Math.round((255 * t) / total);
    }
  }
  return rgba;
}

const crcTable = new Uint32Array(256).map((_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
const crc32 = (buf) => { let c = 0xffffffff; for (const b of buf) c = crcTable[(c ^ b) & 255] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0; };
function chunk(type, data) {
  const len = Buffer.alloc(4); len.writeUInt32BE(data.length);
  const body = Buffer.concat([Buffer.from(type), data]);
  const crc = Buffer.alloc(4); crc.writeUInt32BE(crc32(body));
  return Buffer.concat([len, body, crc]);
}
function png(size) {
  const rgba = render(size);
  const raw = Buffer.alloc((size * 4 + 1) * size);
  for (let y = 0; y < size; y++) { raw[y * (size * 4 + 1)] = 0; rgba.copy(raw, y * (size * 4 + 1) + 1, y * size * 4, (y + 1) * size * 4); }
  const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(size, 0); ihdr.writeUInt32BE(size, 4); ihdr[8] = 8; ihdr[9] = 6;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ihdr), chunk('IDAT', zlib.deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0))]);
}

const sizes = [16, 24, 32, 48, 64, 128, 256, 512];
const pngs = new Map(sizes.map((s) => [s, png(s)]));
for (const s of [32, 64, 128, 256, 512]) fs.writeFileSync(path.join(out, `maxxdsp-logo-${s}.png`), pngs.get(s));

// ICO with PNG-compressed images (Windows Vista and later).
const icoSizes = [16, 24, 32, 48, 64, 128, 256];
const head = Buffer.alloc(6); head.writeUInt16LE(1, 2); head.writeUInt16LE(icoSizes.length, 4);
let offset = 6 + 16 * icoSizes.length;
const dir = [], data = [];
for (const s of icoSizes) {
  const p = pngs.get(s), e = Buffer.alloc(16);
  e[0] = s === 256 ? 0 : s; e[1] = s === 256 ? 0 : s; e.writeUInt16LE(1, 4); e.writeUInt16LE(32, 6);
  e.writeUInt32LE(p.length, 8); e.writeUInt32LE(offset, 12);
  dir.push(e); data.push(p); offset += p.length;
}
fs.writeFileSync(path.join(out, 'maxxdsp.ico'), Buffer.concat([head, ...dir, ...data]));
// A contact sheet for a quick look: 16, 32, 64 and 256 px side by side is easier from the individual files.
console.log('wrote', fs.readdirSync(out).join(', '));
