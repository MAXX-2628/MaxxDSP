// Draws the installer's wizard pictures (BMP) and the GitHub social preview (PNG) from the logo. No dependencies.
// Usage: node make-installer-art.mjs   (run from anywhere; paths are relative to this file)
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const INK = [0x15, 0x17, 0x1a], RED = [0xe4, 0x57, 0x2e];

// ---- read the 512 px logo (our own PNGs: 8-bit RGBA, filter 0, no interlace) ----
function readPng(file) {
  const b = fs.readFileSync(file);
  let o = 8, w = 0, h = 0;
  const idat = [];
  while (o < b.length) {
    const len = b.readUInt32BE(o), type = b.toString('latin1', o + 4, o + 8), data = b.subarray(o + 8, o + 8 + len);
    if (type === 'IHDR') { w = data.readUInt32BE(0); h = data.readUInt32BE(4); }
    if (type === 'IDAT') idat.push(data);
    o += 12 + len;
  }
  const raw = zlib.inflateSync(Buffer.concat(idat)), px = Buffer.alloc(w * h * 4);
  for (let y = 0; y < h; y++) raw.copy(px, y * w * 4, y * (w * 4 + 1) + 1, (y + 1) * (w * 4 + 1));
  return { w, h, px };
}
const logo = readPng(path.join(here, 'maxxdsp-logo-512.png'));

// Box-filter the logo down to size x size and lay it over `canvas` (RGB) at (x, y).
function place(canvas, cw, size, x0, y0) {
  const k = logo.w / size;
  for (let y = 0; y < size; y++) for (let x = 0; x < size; x++) {
    let r = 0, g = 0, bl = 0, a = 0, n = 0;
    for (let sy = Math.floor(y * k); sy < Math.max(Math.floor(y * k) + 1, Math.floor((y + 1) * k)); sy++)
      for (let sx = Math.floor(x * k); sx < Math.max(Math.floor(x * k) + 1, Math.floor((x + 1) * k)); sx++) {
        const i = (sy * logo.w + sx) * 4, al = logo.px[i + 3] / 255;
        r += logo.px[i] * al; g += logo.px[i + 1] * al; bl += logo.px[i + 2] * al; a += al; n++;
      }
    if (!a) continue;
    const cover = a / n, o = ((y0 + y) * cw + (x0 + x)) * 3;
    canvas[o] = Math.round(canvas[o] * (1 - cover) + (r / a) * cover);
    canvas[o + 1] = Math.round(canvas[o + 1] * (1 - cover) + (g / a) * cover);
    canvas[o + 2] = Math.round(canvas[o + 2] * (1 - cover) + (bl / a) * cover);
  }
}
function blank(w, h) {
  const c = Buffer.alloc(w * h * 3);
  for (let i = 0; i < w * h; i++) { c[i * 3] = INK[0]; c[i * 3 + 1] = INK[1]; c[i * 3 + 2] = INK[2]; }
  return c;
}
function bar(c, w, x, y, bw, bh) {
  for (let yy = y; yy < y + bh; yy++) for (let xx = x; xx < x + bw; xx++) { const o = (yy * w + xx) * 3; c[o] = RED[0]; c[o + 1] = RED[1]; c[o + 2] = RED[2]; }
}

function bmp(w, h, rgb) {   // 24-bit, bottom-up, rows padded to 4 bytes
  const stride = Math.ceil((w * 3) / 4) * 4, out = Buffer.alloc(54 + stride * h);
  out.write('BM'); out.writeUInt32LE(out.length, 2); out.writeUInt32LE(54, 10); out.writeUInt32LE(40, 14);
  out.writeInt32LE(w, 18); out.writeInt32LE(h, 22); out.writeUInt16LE(1, 26); out.writeUInt16LE(24, 28);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const s = (y * w + x) * 3, d = 54 + (h - 1 - y) * stride + x * 3;
    out[d] = rgb[s + 2]; out[d + 1] = rgb[s + 1]; out[d + 2] = rgb[s];
  }
  return out;
}

const outDir = path.join(here, '..', '..', 'installer', 'art');
fs.mkdirSync(outDir, { recursive: true });

// Inno Setup picks the size that matches the display scale: 100, 125, 150, 200 %.
for (const [pct, f] of [[100, 1], [125, 1.25], [150, 1.5], [200, 2]]) {
  const W = Math.round(164 * f), H = Math.round(314 * f), c = blank(W, H), s = Math.round(W * 0.72);
  place(c, W, s, Math.round((W - s) / 2), Math.round(H * 0.18));
  bar(c, W, 0, H - Math.round(6 * f), W, Math.round(6 * f));
  fs.writeFileSync(path.join(outDir, `wizard-large-${pct}.bmp`), bmp(W, H, c));
  const sw = Math.round(55 * f), sh = Math.round(58 * f), sc = blank(sw, sh), ss = Math.round(sh * 0.86);
  place(sc, sw, ss, Math.round((sw - ss) / 2), Math.round((sh - ss) / 2));
  fs.writeFileSync(path.join(outDir, `wizard-small-${pct}.bmp`), bmp(sw, sh, sc));
}

// ---- GitHub social preview: 1280 x 640, the mark on ink ----
const crcTable = new Uint32Array(256).map((_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
const crc32 = (buf) => { let c = 0xffffffff; for (const b of buf) c = crcTable[(c ^ b) & 255] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0; };
const chunk = (type, data) => {
  const len = Buffer.alloc(4); len.writeUInt32BE(data.length);
  const body = Buffer.concat([Buffer.from(type), data]), crc = Buffer.alloc(4); crc.writeUInt32BE(crc32(body));
  return Buffer.concat([len, body, crc]);
};
const W = 1280, H = 640, sc = blank(W, H);
place(sc, W, 360, (W - 360) / 2, 110);
bar(sc, W, 0, H - 14, W, 14);
const raw = Buffer.alloc((W * 3 + 1) * H);
for (let y = 0; y < H; y++) sc.copy(raw, y * (W * 3 + 1) + 1, y * W * 3, (y + 1) * W * 3);
const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(W, 0); ihdr.writeUInt32BE(H, 4); ihdr[8] = 8; ihdr[9] = 2;
fs.writeFileSync(path.join(here, 'social-preview.png'), Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ihdr), chunk('IDAT', zlib.deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0))]));
console.log('wrote', fs.readdirSync(outDir).join(', '), '+ social-preview.png');
