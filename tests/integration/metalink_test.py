"""Actual CLI/XML/mirror transfers against owned origins, without public downloads."""
import argparse
import contextlib
import hashlib
import http.server
import json
import os
from pathlib import Path
import re
import sqlite3
import subprocess
import sys
import tempfile
import threading
import socket
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'support'))
from proxy_fixture import RecordingProxy
from completion_scan_test import scan_arguments
from native_budget_test import seed, usage, policy
from adaptive_http_test import shared_text

DATA = bytes(range(256)) * 4097
HASH = hashlib.sha256(DATA).hexdigest()


class Origin(http.server.ThreadingHTTPServer):
    daemon_threads = True
    request_queue_size = 64

    def __init__(self):
        self.hits = []
        super().__init__(('127.0.0.1', 0), Handler)
        self.thread = threading.Thread(target=self.serve_forever, daemon=True)
        self.thread.start()

    def url(self, path):
        return f'http://127.0.0.1:{self.server_port}{path}'

    def close(self):
        self.shutdown()
        self.server_close()
        self.thread.join(5)


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *_):
        pass

    def handle(self):
        try:
            super().handle()
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
            pass

    def do_GET(self):
        self.server.hits.append((self.path, dict(self.headers)))
        if self.path.startswith('/missing'):
            self.send_error(404)
            return
        if self.path == '/manifest.meta4':
            body = manifest(self.server).encode()
        elif self.path.startswith('/bad') or self.path == '/slowbad':
            body = b'x' * len(DATA)
        elif self.path.startswith('/short'):
            body = DATA[:-1]
        else:
            body = DATA
        match = re.fullmatch(r'bytes=(\d+)-(\d*)', self.headers.get('Range', ''))
        start, end = (int(match[1]), int(match[2] or len(body) - 1)) if match else (0, len(body) - 1)
        if not 0 <= start <= end < len(body):
            self.send_error(416)
            return
        self.send_response(206 if match else 200)
        self.send_header('Content-Length', str(end - start + 1))
        self.send_header('ETag', '"owned-metalink-v1"')
        self.send_header('Accept-Ranges', 'bytes')
        if match:
            self.send_header('Content-Range', 'bytes 1-1/999' if self.path == '/invalidprobe'
                             else f'bytes {start}-{end}/{len(body)}')
        self.end_headers()
        if self.path.startswith('/slow') and end > start:
            for position in range(start, end + 1, 4096):
                self.wfile.write(body[position:min(position + 4096, end + 1)])
                self.wfile.flush()
                time.sleep(0.015)
        else:
            self.wfile.write(body[start:end + 1])


def manifest(origin):
    return ("<metalink xmlns='urn:ietf:params:xml:ns:metalink'><file name='nested/file.bin'>"
            f"<size>{len(DATA)}</size><hash type='sha-256'>{HASH}</hash>"
            f"<url priority='1'>{origin.url('/missing')}</url>"
            f"<url priority='2'>{origin.url('/good')}</url></file></metalink>")


def call(cli, *arguments, ok=True):
    environment = os.environ.copy()
    environment['MASKPILOT_METALINK_TEST_COOKIE'] = 'manifest-private=yes'
    # This suite retains the ordered single-source failover contract. Parallel origins
    # have a separate real-client fixture, including overlap and shared recovery.
    arguments = (*arguments, '--connections', '1') if '--connections' not in arguments else arguments
    result = subprocess.run([str(cli), *map(str, arguments)], capture_output=True, text=True, timeout=90,
                            env=environment)
    assert (result.returncode == 0) == ok, (result.returncode, result.stdout, result.stderr)
    return result


def rows(data):
    with contextlib.closing(sqlite3.connect(data / 'tasks.db')) as database:
        return database.execute('SELECT state,mirror_options,expected_sha256 FROM tasks').fetchall()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cli', required=True, type=Path)
    parser.add_argument('--scanner', required=True, type=Path)
    args = parser.parse_args()
    origin = Origin()
    try:
        with tempfile.TemporaryDirectory(prefix='maskpilot-metalink-') as temporary:
            root = Path(temporary).resolve()
            local = root / 'source.meta4'
            local.write_text(manifest(origin), encoding='utf-8')
            for source in (local, origin.url('/manifest.meta4')):
                case = root / ('local' if isinstance(source, Path) else 'remote')
                target, data = case / 'files', case / 'data'
                inspected = call(args.cli, source, target, data, '--inspect-metalink')
                result = json.loads(inspected.stdout.strip())
                assert result['files'][0]['sha256'] == HASH
                assert not target.exists() and not rows(data)
                before = len(origin.hits)
                call(args.cli, source, target, data, '--metalink', '--paused')
                assert len(rows(data)) == 1 and rows(data)[0][0] == 5 and not target.exists()
                assert all(path == '/manifest.meta4' for path, _ in origin.hits[before:])
                with contextlib.closing(sqlite3.connect(data / 'tasks.db')) as database:
                    identifier = database.execute('SELECT id FROM tasks').fetchone()[0]
                call(args.cli, '--resume', identifier, data)
                assert (target / 'nested/file.bin').read_bytes() == DATA
                assert rows(data)[0][0] == 9
            for failure in ('missing', 'bad', 'short', 'invalidprobe'):
                case = root / failure
                target, data = case / 'final.bin', case / 'data'
                call(args.cli, origin.url('/' + failure), target, data,
                     '--mirror', origin.url('/good'), '--sha256', HASH,
                     '--expected-bytes', len(DATA))
                assert target.read_bytes() == DATA and rows(data)[0][0] == 9
                assert HASH in rows(data)[0][2] and '/good' in rows(data)[0][1]
                with contextlib.closing(sqlite3.connect(data / 'tasks.db')) as database:
                    response, downloaded = database.execute('SELECT response_url,downloaded FROM tasks').fetchone()
                assert response == origin.url('/good') and downloaded == len(DATA)
                if failure == 'bad':
                    caches = list((data / 'parts').rglob('mirrors'))
                    # Each source has separate durable resume state, never mixed ranges.
                    assert caches, list(data.iterdir())
            case = root / 'unverified'
            before = len(origin.hits)
            call(args.cli, origin.url('/bad'), case / 'final.bin', case / 'data',
                 '--mirror', origin.url('/good'), ok=False)
            assert len(origin.hits) == before and not (case / 'final.bin').exists()
            case = root / 'interrupted'
            target, data = case / 'final.bin', case / 'data'
            process = subprocess.Popen([str(args.cli), origin.url('/slowbad'), str(target), str(data),
                                        '--mirror', origin.url('/good'), '--sha256', HASH,
                                        '--connections', '1'], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            try:
                deadline = time.monotonic() + 15
                while time.monotonic() < deadline:
                    offsets = list((data / 'parts').rglob('offset-*')) if data.exists() else []
                    committed = []
                    for offset in offsets:
                        try:
                            committed.append(int(shared_text(offset)))
                        except (OSError, ValueError):
                            pass
                    if any(262144 <= value < len(DATA) for value in committed):
                        break
                    assert process.poll() is None, process.communicate()
                    time.sleep(0.01)
                else:
                    raise AssertionError('No durable partial mirror payload within 15 seconds')
                process.kill()
                stdout, _ = process.communicate(timeout=10)
                identifier = re.search(rb'TASK_ID ([a-f0-9]+)', stdout)[1].decode()
            finally:
                if process.poll() is None:
                    process.kill()
                    process.communicate(timeout=10)
            before = len(origin.hits)
            assert not target.exists()
            call(args.cli, '--resume', identifier, data)
            assert target.read_bytes() == DATA and rows(data)[0][0] == 9
            resumed = [headers.get('Range', '') for path, headers in origin.hits[before:] if path == '/slowbad']
            assert any(re.match(r'bytes=[1-9][0-9]*-', value) for value in resumed), resumed
            case = root / 'all-bad'
            call(args.cli, origin.url('/bad'), case / 'final.bin', case / 'data',
                 '--mirror', origin.url('/bad2'), '--sha256', HASH, ok=False)
            assert not (case / 'final.bin').exists() and rows(case / 'data')[0][0] == 13
            case = root / 'scan-rejection'
            target, data, record = case / 'final.bin', case / 'data', case / 'scan.json'
            before = len(origin.hits)
            call(args.cli, *scan_arguments(args.scanner, 'reject', record, target),
                 origin.url('/good'), target, data, '--mirror', origin.url('/unused'),
                 '--sha256', HASH, ok=False)
            assert record.exists() and not target.exists()
            assert not any(path == '/unused' for path, _ in origin.hits[before:])
            assert rows(data)[0][0] == 13
            case = root / 'preserve'
            case.mkdir()
            target = case / 'final.bin'
            target.write_bytes(b'preserve')
            before = len(origin.hits)
            call(args.cli, origin.url('/good'), target, case / 'data', '--mirror', origin.url('/unused'),
                 '--sha256', HASH)
            assert target.read_bytes() == b'preserve'
            with contextlib.closing(sqlite3.connect(case / 'data/tasks.db')) as database:
                selected = Path(database.execute('SELECT destination FROM tasks').fetchone()[0])
            assert selected != target and selected.read_bytes() == DATA
            assert not any(path == '/unused' for path, _ in origin.hits[before:])
            case = root / 'disk-refusal'
            target, data = case / 'final.bin', case / 'data'
            call(args.cli, origin.url('/good'), target, data, '--mirror', origin.url('/unused'),
                 '--sha256', HASH, '--paused')
            with contextlib.closing(sqlite3.connect(data / 'tasks.db')) as database:
                identifier = database.execute('SELECT id FROM tasks').fetchone()[0]
            cache = data / 'parts' / identifier
            cache.mkdir(parents=True, exist_ok=True)
            (cache / 'mirrors').write_bytes(b'owned-disk-conflict')
            before = len(origin.hits)
            call(args.cli, '--resume', identifier, data, ok=False)
            assert not target.exists() and rows(data)[0][0] == 13
            assert not any(path == '/unused' for path, _ in origin.hits[before:])
            assert (cache / 'mirrors').read_bytes() == b'owned-disk-conflict'
            case = root / 'budget'
            target, data = case / 'final.bin', case / 'data'
            seed(args.cli, data, 262144)
            before = len(origin.hits)
            call(args.cli, origin.url('/good'), target, data, '--mirror', origin.url('/unused'),
                 '--sha256', HASH, ok=False)
            assert not target.exists() and rows(data)[0][0] == 17
            assert not any(path == '/unused' for path, _ in origin.hits[before:])
            assert usage(data)[0] == 262144
            policy(data, len(DATA) * 3)
            with contextlib.closing(sqlite3.connect(data / 'tasks.db')) as database:
                identifier = database.execute('SELECT id FROM tasks').fetchone()[0]
            call(args.cli, '--resume', identifier, data)
            assert target.read_bytes() == DATA
            for kind in ('http', 'socks5'):
                proxy = RecordingProxy(kind, 'mirror-user', 'mirror-private', mappings={
                    'mirror-primary.invalid': '127.0.0.1', 'mirror-alternative.invalid': '127.0.0.1'})
                try:
                    case = root / kind
                    call(args.cli, f'http://mirror-primary.invalid:{origin.server_port}/missing',
                         case / 'final.bin', case / 'data',
                         '--mirror', f'http://mirror-alternative.invalid:{origin.server_port}/good', '--sha256', HASH,
                         '--proxy', proxy.url(), '--proxy-user', 'mirror-user',
                         '--proxy-password', 'mirror-private')
                    assert (case / 'final.bin').read_bytes() == DATA
                    snapshot = proxy.snapshot()
                    assert snapshot['forwarded_bytes'] >= len(DATA)
                    assert snapshot['auth_accepted'] >= 1
                    call(args.cli, origin.url('/manifest.meta4'), case / 'manifest-files', case / 'manifest-data',
                         '--metalink', '--source-cookie-env', 'MASKPILOT_METALINK_TEST_COOKIE', '--proxy', proxy.url(),
                         '--proxy-user', 'mirror-user', '--proxy-password', 'mirror-private')
                    assert (case / 'manifest-files/nested/file.bin').read_bytes() == DATA
                    for path, headers in origin.hits:
                        assert 'Proxy-Authorization' not in headers
                        if path != '/manifest.meta4':
                            assert 'Cookie' not in headers
                finally:
                    proxy.close()
            # A selected unavailable route must never contact either origin directly.
            with socket.socket() as reserved:
                reserved.bind(('127.0.0.1', 0))
                dead_port = reserved.getsockname()[1]
                case = root / 'route-refusal'
                before = len(origin.hits)
                call(args.cli, origin.url('/good'), case / 'final.bin', case / 'data',
                     '--mirror', origin.url('/unused'), '--sha256', HASH,
                     '--proxy', f'http://127.0.0.1:{dead_port}', ok=False)
                assert len(origin.hits) == before and not (case / 'final.bin').exists()
        print('PASS Metalink local/remote preview, paused restart, missing/hash/size failover, independent caches, scanner/local refusal without failover, authenticated HTTP/SOCKS5 routes')
    finally:
        origin.close()


if __name__ == '__main__':
    main()
