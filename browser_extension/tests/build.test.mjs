import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {inflateSync} from 'node:zlib';
import {createHash} from 'node:crypto';

test('both distributable manifests reference valid deterministic PNG assets', () => {
  for (const directory of ['dist', 'dist-firefox']) {
    const base = new URL(`../${directory}/`, import.meta.url);
    const manifest = JSON.parse(readFileSync(new URL('manifest.json', base), 'utf8'));
    for (const size of [16, 32, 48, 128]) {
      const png = readFileSync(new URL(manifest.icons[size], base));
      assert.deepEqual([...png.subarray(0, 8)], [137, 80, 78, 71, 13, 10, 26, 10]);
      assert.equal(png.readUInt32BE(16), size);
      assert.equal(png.readUInt32BE(20), size);
      const parts = [];
      for (let offset = 8; offset < png.length;) {
        const length = png.readUInt32BE(offset);
        if (png.toString('ascii', offset + 4, offset + 8) === 'IDAT')
          parts.push(png.subarray(offset + 8, offset + 8 + length));
        offset += 12 + length;
      }
      assert.equal(inflateSync(Buffer.concat(parts)).length, size * (size * 4 + 1));
    }
    if (directory === 'dist') {
      const id = createHash('sha256').update(Buffer.from(manifest.key, 'base64')).digest('hex').slice(0, 32)
        .replace(/[0-9a-f]/g, value => String.fromCharCode(97 + parseInt(value, 16)));
      assert.equal(id, 'epdfgbhpbpkpephcfmemmadlblpodnfo');
    } else assert.equal(manifest.browser_specific_settings.gecko.id, 'downloads@maskpilot.invalid');
    assert(!manifest.permissions.includes('webRequestBlocking'));
    assert(!manifest.content_security_policy.extension_pages.includes('unsafe-eval'));
  }
});

test('Firefox discloses native handoff data instead of claiming no transmission', () => {
  const manifest = JSON.parse(readFileSync(new URL('../dist-firefox/manifest.json', import.meta.url), 'utf8'));
  const gecko = manifest.browser_specific_settings.gecko;
  assert.deepEqual([...gecko.data_collection_permissions.required].sort(),
    ['browsingActivity', 'websiteActivity', 'websiteContent']);
  assert(Number.parseInt(gecko.strict_min_version, 10) >= 140);
});
