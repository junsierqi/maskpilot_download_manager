"""Deterministic unsigned store archives and review sources; never signs or publishes."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT.parent / 'out/browser-extension'


def archive(destination, files):
    with zipfile.ZipFile(destination, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=9) as output:
        for name, content in sorted(files.items()):
            item = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
            item.compress_type = zipfile.ZIP_DEFLATED
            item.create_system = 3
            item.external_attr = 0o100644 << 16
            output.writestr(item, content)


def main():
    subprocess.run(['npm.cmd' if sys.platform == 'win32' else 'npm', 'run', 'build'], cwd=ROOT, check=True)
    OUTPUT.mkdir(parents=True, exist_ok=True)
    version = json.loads((ROOT / 'package.json').read_text())['version']
    products = {}
    scripts = [p.stem + '.js' for p in (ROOT / 'src').glob('*.ts')]
    for kind, directory in [('chromium', 'dist'), ('firefox', 'dist-firefox')]:
        built = ROOT / directory
        names = ['manifest.json', 'popup.html', 'popup.css', *scripts,
                 *[f'icons/icon-{size}.png' for size in (16, 32, 48, 128)]]
        files = {name: (built / name).read_bytes() for name in names}
        manifest = json.loads(files['manifest.json'])
        if manifest['version'] != version:
            raise ValueError('Extension package/manifest versions differ')
        filename = f'MaskPilot-{version}-{kind}-unsigned.zip'
        archive(OUTPUT / filename, files)
        products[kind] = filename
    sources = {}
    for directory in ('src', 'manifests', 'scripts', 'tests'):
        for file in (ROOT / directory).rglob('*'):
            if file.is_file() and '__pycache__' not in file.parts:
                sources[file.relative_to(ROOT).as_posix()] = file.read_bytes()
    for name in ('package.json', 'package-lock.json', 'tsconfig.json', 'README.md'):
        sources[name] = (ROOT / name).read_bytes()
    sources['LICENSE'] = (ROOT.parent / 'LICENSE').read_bytes()
    filename = f'MaskPilot-{version}-review-sources.zip'
    archive(OUTPUT / filename, sources)
    products['sources'] = filename
    report = {'version': version, 'signed': False, 'published': False,
              'artifacts': {kind: {'file': name, 'sha256': hashlib.sha256((OUTPUT / name).read_bytes()).hexdigest()}
                            for kind, name in products.items()}}
    (OUTPUT / 'manifest.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
