"""Current-user Linux/macOS native hosts with bounded ownership/restoration journals."""
import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import sys
import uuid

HOST = 'com.maskpilot.downloads'
CHROMIUM_ID = 'epdfgbhpbpkpephcfmemmadlblpodnfo'
FIREFOX_ID = 'downloads@maskpilot.invalid'
MAX_FILE = 65536


def safe(path):
    path = path.absolute()
    for parent in (path, *path.parents):
        if parent.is_symlink():
            raise ValueError('Browser registration paths must not contain symbolic links')
    return path


def read(path):
    safe(path)
    if not path.exists():
        return None
    if not path.is_file() or path.stat().st_size > MAX_FILE:
        raise ValueError('Browser registration file is not a bounded ordinary file')
    return path.read_bytes()


def atomic(path, content):
    safe(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    safe(path.parent)
    temporary = path.with_name(path.name + '.' + uuid.uuid4().hex + '.new')
    with temporary.open('xb') as output:
        os.chmod(temporary, 0o600)
        output.write(content)
        output.flush()
        os.fsync(output.fileno())
    os.replace(temporary, path)


def json_bytes(value):
    return (json.dumps(value, indent=2, sort_keys=True) + '\n').encode()


def locations(home, system):
    if system == 'linux':
        root = home / '.config'
        folders = {'chrome': root / 'google-chrome', 'chromium': root / 'chromium',
                   'edge': root / 'microsoft-edge', 'brave': root / 'BraveSoftware/Brave-Browser',
                   'vivaldi': root / 'vivaldi', 'opera': root / 'opera'}
        result = {name: folder / 'NativeMessagingHosts' / (HOST + '.json') for name, folder in folders.items()}
        result['firefox'] = home / '.mozilla/native-messaging-hosts' / (HOST + '.json')
        return result
    if system == 'darwin':
        root = home / 'Library/Application Support'
        folders = {'chrome': 'Google/Chrome', 'chromium': 'Chromium', 'edge': 'Microsoft Edge',
                   'brave': 'BraveSoftware/Brave-Browser', 'vivaldi': 'Vivaldi', 'opera': 'com.operasoftware.Opera',
                   'firefox': 'Mozilla'}
        return {name: root / folder / 'NativeMessagingHosts' / (HOST + '.json')
                for name, folder in folders.items()}
    raise ValueError('Use register-browser.ps1 on Windows')


def register(installation, home, system, browsers, extra_ids=(), data=None, unregister=False):
    installation, home = safe(installation), safe(home)
    paths = locations(home, system)
    bridge = installation / 'native-bridge.json'
    journal_path = installation / 'browser-registration-posix.json'
    allowed_paths = {str(path) for path in (*paths.values(), bridge)}
    saved = read(journal_path)
    journal = json.loads(saved) if saved else None
    if saved is not None and (not isinstance(journal, dict) or not journal):
        raise ValueError('Invalid browser registration journal')
    if journal:
        if (journal.get('schema') != 1 or journal.get('installation') != str(installation)
                or not isinstance(journal.get('entries'), list) or not 2 <= len(journal['entries']) <= 8):
            raise ValueError('Invalid browser registration journal')
        seen = set()
        for entry in journal['entries']:
            if set(entry) != {'path', 'original', 'installed_sha256'}:
                raise ValueError('Invalid browser registration entry')
            name = entry['path']
            if name not in allowed_paths or name in seen:
                raise ValueError('Journal path is outside browser registration scope')
            seen.add(name)
            if entry['original'] is not None:
                original = base64.b64decode(entry['original'], validate=True)
                if len(original) > MAX_FILE:
                    raise ValueError('Prior browser manifest exceeds limit')
            if (not isinstance(entry['installed_sha256'], str) or len(entry['installed_sha256']) != 64
                    or any(c not in '0123456789abcdef' for c in entry['installed_sha256'])):
                raise ValueError('Invalid browser ownership hash')
    if unregister:
        if not journal:
            return
        # Validate every path before making changes; external content is never removed.
        current = [(entry, read(Path(entry['path']))) for entry in journal['entries']]
        for entry, content in current:
            if content is None or hashlib.sha256(content).hexdigest() != entry['installed_sha256']:
                continue
            path = Path(entry['path'])
            if entry['original'] is None:
                path.unlink()
            else:
                atomic(path, base64.b64decode(entry['original'], validate=True))
        journal_path.unlink()
        return
    if not browsers or len(set(browsers)) != len(browsers) or any(name not in paths for name in browsers):
        raise ValueError('Choose distinct supported browsers')
    if len(extra_ids) > 7 or any(len(value) != 32 or any(c not in 'abcdefghijklmnop' for c in value)
                                 for value in extra_ids):
        raise ValueError('Store IDs must contain exactly 32 letters a-p')
    for name in ('maskpilot', 'maskpilot_native_host'):
        if not safe(installation / name).is_file():
            raise ValueError('Desktop and native host executables must be installed together')
    origins = ['chrome-extension://' + value + '/' for value in dict.fromkeys([CHROMIUM_ID, *extra_ids])]
    config = {'allowedOrigins': origins, 'allowedFirefoxExtensions': [FIREFOX_ID],
              'desktopPath': str(installation / 'maskpilot')}
    if data is not None:
        config['dataDirectory'] = str(data.absolute())
    planned = {bridge: json_bytes(config)}
    for browser in browsers:
        manifest = {'name': HOST, 'description': 'MaskPilot download bridge',
                    'path': str(installation / 'maskpilot_native_host'), 'type': 'stdio'}
        manifest['allowed_extensions' if browser == 'firefox' else 'allowed_origins'] = (
            [FIREFOX_ID] if browser == 'firefox' else origins)
        planned[paths[browser]] = json_bytes(manifest)
    if journal:
        entries = {entry['path']: entry for entry in journal['entries']}
        if set(entries) != {str(path) for path in planned}:
            raise ValueError('Unregister before changing the registered browser selection')
        for path, content in planned.items():
            expected = entries[str(path)]['installed_sha256']
            previous = read(path)
            original = entries[str(path)]['original']
            original = base64.b64decode(original) if original is not None else None
            if hashlib.sha256(content).hexdigest() != expected:
                raise ValueError('Unregister before changing browser IDs or installation settings')
            if previous != original and (previous is None or hashlib.sha256(previous).hexdigest() != expected):
                raise ValueError('Browser registration changed outside this installation')
    else:
        entries = []
        for path, content in planned.items():
            original = read(path)
            entries.append({'path': str(path), 'original': base64.b64encode(original).decode() if original is not None else None,
                            'installed_sha256': hashlib.sha256(content).hexdigest()})
        journal = {'schema': 1, 'installation': str(installation), 'entries': entries}
        encoded = json_bytes(journal)
        if len(encoded) > MAX_FILE:
            raise ValueError('Browser restoration journal exceeds limit')
        # Exclusive journal publication precedes every manifest/config change.
        with journal_path.open('xb') as output:
            os.chmod(journal_path, 0o600)
            output.write(encoded)
            output.flush()
            os.fsync(output.fileno())
    for path, content in planned.items():
        atomic(path, content)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--install-directory', type=Path, required=True)
    parser.add_argument('--data-directory', type=Path)
    parser.add_argument('--browser', action='append', default=[])
    parser.add_argument('--additional-chromium-id', action='append', default=[])
    parser.add_argument('--unregister', action='store_true')
    args = parser.parse_args()
    register(args.install_directory, Path.home(), sys.platform, args.browser,
             args.additional_chromium_id, args.data_directory, args.unregister)
    print('Restored owned browser registrations' if args.unregister else 'Registered selected current-user browser hosts')


if __name__ == '__main__':
    main()
