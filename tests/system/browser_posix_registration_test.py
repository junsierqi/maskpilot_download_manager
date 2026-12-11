"""POSIX browser path policy and restoration, exercised only under an owned temp home."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('register_browser', ROOT / 'scripts/register_browser.py')
registration = importlib.util.module_from_spec(spec)
spec.loader.exec_module(registration)


class BrowserRegistration(unittest.TestCase):
    def test_install_retry_restore_and_external_edits(self):
        for system in ('linux', 'darwin'):
            with self.subTest(system=system), tempfile.TemporaryDirectory() as temporary:
                # Resolve the platform's temp-home alias (macOS /var -> /private/var).
                root = Path(temporary).resolve()
                installation, home = root / 'app', root / 'home'
                installation.mkdir()
                for name in ('maskpilot', 'maskpilot_native_host'):
                    (installation / name).write_bytes(b'x' * 70000)
                paths = registration.locations(home, system)
                paths['chrome'].parent.mkdir(parents=True)
                paths['chrome'].write_bytes(b'original chrome manifest\n')
                original_config = b'{"prior":"preserve"}'
                (installation / 'native-bridge.json').write_bytes(original_config)
                browsers = list(paths)
                registration.register(installation, home, system, browsers, ['a' * 32])
                journal = installation / 'browser-registration-posix.json'
                original_journal = journal.read_bytes()
                for browser, path in paths.items():
                    manifest = json.loads(path.read_bytes())
                    if browser == 'firefox':
                        self.assertEqual(manifest['allowed_extensions'], [registration.FIREFOX_ID])
                    else:
                        self.assertEqual(len(manifest['allowed_origins']), 2)
                        self.assertNotIn('*', ''.join(manifest['allowed_origins']))
                registration.register(installation, home, system, browsers, ['a' * 32])
                self.assertEqual(journal.read_bytes(), original_journal)
                # An interrupted install can have its journal but not every manifest.
                paths['firefox'].unlink()
                registration.register(installation, home, system, browsers, ['a' * 32])
                self.assertTrue(paths['firefox'].is_file())
                with self.assertRaises(ValueError):
                    registration.register(installation, home, system, browsers, ['b' * 32])
                paths['brave'].write_bytes(b'external owner')
                with self.assertRaises(ValueError):
                    registration.register(installation, home, system, browsers, ['a' * 32])
                registration.register(installation, home, system, [], unregister=True)
                self.assertEqual(paths['chrome'].read_bytes(), b'original chrome manifest\n')
                self.assertEqual(paths['brave'].read_bytes(), b'external owner')
                self.assertEqual((installation / 'native-bridge.json').read_bytes(), original_config)
                self.assertFalse(paths['firefox'].exists())
                self.assertFalse(journal.exists())

    def test_bad_inputs_and_tampered_journal_preserve_files(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            for name in ('maskpilot', 'maskpilot_native_host'):
                (root / name).write_bytes(b'fixture')
            for ids in (['*' * 32], ['p' * 31], ['z' * 32]):
                with self.assertRaises(ValueError):
                    registration.register(root, root / 'home', 'linux', ['chrome'], ids)
                self.assertFalse((root / 'native-bridge.json').exists())
            registration.register(root, root / 'home', 'linux', ['chrome'])
            journal_path = root / 'browser-registration-posix.json'
            journal = json.loads(journal_path.read_bytes())
            victim = root / 'unrelated.txt'
            victim.write_text('preserve')
            journal['entries'][0]['path'] = str(victim)
            journal_path.write_text(json.dumps(journal))
            with self.assertRaises(ValueError):
                registration.register(root, root / 'home', 'linux', [], unregister=True)
            self.assertEqual(victim.read_text(), 'preserve')
            self.assertTrue(journal_path.exists())


if __name__ == '__main__':
    unittest.main()
