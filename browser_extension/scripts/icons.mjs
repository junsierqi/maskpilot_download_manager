// Rasterize the existing resources/icons/app.svg geometry using built-in Node APIs.
// Store manifests require PNGs. No network, font or platform graphics dependency.
import {deflateSync} from 'node:zlib';
import {mkdirSync, writeFileSync} from 'node:fs';
import path from 'node:path';

function crc32(bytes) {
  let crc = 0xffffffff;
  for (const byte of bytes) {
    crc ^= byte;
    for (let bit = 0; bit < 8; ++bit) crc = (crc >>> 1) ^ ((crc & 1) ? 0xedb88320 : 0);
  }
  return (crc ^ 0xffffffff) >>> 0;
}
function chunk(type, data) {
  const name = Buffer.from(type), length = Buffer.alloc(4), checksum = Buffer.alloc(4);
  length.writeUInt32BE(data.length);
  checksum.writeUInt32BE(crc32(Buffer.concat([name, data])));
  return Buffer.concat([length, name, data, checksum]);
}
const segments = [[32, 13, 32, 40], [21, 29, 32, 40], [32, 40, 43, 29],
  [17, 45, 17, 51], [17, 51, 47, 51], [47, 51, 47, 45]];
function white(x, y) {
  return segments.some(([ax, ay, bx, by]) => {
    const t = Math.max(0, Math.min(1, ((x - ax) * (bx - ax) + (y - ay) * (by - ay)) /
      ((bx - ax) ** 2 + (by - ay) ** 2)));
    return Math.hypot(x - ax - t * (bx - ax), y - ay - t * (by - ay)) <= 2.5;
  });
}
export function writeIcons(directory) {
  mkdirSync(directory, {recursive: true});
  for (const size of [16, 32, 48, 128]) {
    const pixels = Buffer.alloc(size * (size * 4 + 1));
    for (let y = 0; y < size; ++y) for (let x = 0; x < size; ++x) {
      let alpha = 0, bright = 0;
      for (let sy = 0; sy < 4; ++sy) for (let sx = 0; sx < 4; ++sx) {
        const px = (x + (sx + 0.5) / 4) * 64 / size, py = (y + (sy + 0.5) / 4) * 64 / size;
        const dx = Math.max(16 - px, 0, px - 48), dy = Math.max(16 - py, 0, py - 48);
        if (dx * dx + dy * dy <= 16 * 16) { ++alpha; if (white(px, py)) ++bright; }
      }
      const offset = y * (size * 4 + 1) + 1 + x * 4;
      for (const [index, base] of [40, 100, 237].entries())
        pixels[offset + index] = alpha ? Math.round(base + (255 - base) * bright / alpha) : 0;
      pixels[offset + 3] = Math.round(alpha * 255 / 16);
    }
    const header = Buffer.alloc(13);
    header.writeUInt32BE(size, 0); header.writeUInt32BE(size, 4); header[8] = 8; header[9] = 6;
    writeFileSync(path.join(directory, `icon-${size}.png`), Buffer.concat([
      Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', header),
      chunk('IDAT', deflateSync(pixels, {level: 9})), chunk('IEND', Buffer.alloc(0))]));
  }
}
