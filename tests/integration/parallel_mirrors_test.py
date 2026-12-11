"""Independent origins prove actual striped ranges, recovery and publication gates."""
import argparse
import contextlib
import hashlib
import http.server
import random
import re
import socket
import sqlite3
import subprocess
import tempfile
import threading
import time
from pathlib import Path

from completion_scan_test import scan_arguments
from native_budget_test import seed, usage
from proxy_fixture import RecordingProxy
from adaptive_http_test import shared_text

DATA = random.Random(18271).randbytes(4 * 1024 * 1024 + 173)
DIGEST = hashlib.sha256(DATA).hexdigest()


class Cohort:
    def __init__(self):
        self.lock = threading.Lock()
        self.active = set()
        self.overlap = False
        self.both = threading.Event()
        self.hits = []
        self.held_probe = threading.Event()
        self.release_probe = threading.Event()


class Origin(http.server.ThreadingHTTPServer):
    daemon_threads = True
    request_queue_size = 64

    def __init__(self, cohort, name):
        self.cohort, self.name = cohort, name
        super().__init__(('127.0.0.1', 0), Handler)
        self.thread = threading.Thread(target=self.serve_forever, daemon=True)
        self.thread.start()

    def url(self, profile):
        return f'http://127.0.0.1:{self.server_port}/{profile}'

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
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError, socket.timeout):
            pass

    def do_GET(self):
        cohort, name = self.server.cohort, self.server.name
        match = re.fullmatch(r'bytes=(\d+)-(\d+)', self.headers.get('Range', ''))
        start, end = (int(match[1]), int(match[2])) if match else (0, len(DATA) - 1)
        probe = match and start == end == 0
        with cohort.lock:
            cohort.hits.append((name, self.path, start, end, dict(self.headers)))
        if self.path.startswith('/heldprobe') and probe:
            cohort.held_probe.set()
            cohort.release_probe.wait(12)
        if self.path == '/missing':
            self.send_error(404)
            return
        body = DATA[:-1] if self.path == '/short' else DATA[:12345] if self.path == '/small' else DATA
        if self.path == '/norange':
            match, start, end = None, 0, len(body) - 1
        if start > end or end >= len(body):
            self.send_error(416)
            return
        self.send_response(206 if match else 200)
        self.send_header('Content-Length', str(end - start + 1))
        # Deliberately distinct ETags: identity cannot be inferred by comparing hosts' tags.
        tag = f'"{name}-stable"' if probe or self.path != '/changed' else f'"{name}-changed"'
        if self.path == '/badtag':
            tag = f'"{name}\tstable"'
        self.send_header('ETag', tag)
        self.send_header('Content-Type', 'application/octet-stream')
        if match:
            self.send_header('Content-Range', f'bytes {start}-{end}/{len(body)}')
        self.end_headers()
        if probe:
            self.wfile.write(body[:1])
            return
        if self.path == '/drop':
            self.wfile.write(body[start:min(start + 8192, end + 1)])
            self.wfile.flush()
            self.close_connection = True
            return
        # Require two independent servers to be receiving ranges at the same time.
        with cohort.lock:
            cohort.active.add(name)
            if len(cohort.active) == 2:
                cohort.overlap = True
                cohort.both.set()
        try:
            if self.path == '/overlap':
                cohort.both.wait(3)
            for offset in range(start, end + 1, 8192):
                chunk = body[offset:min(offset + 8192, end + 1)]
                if self.path == '/corrupt':
                    chunk = bytes(value ^ 0xff for value in chunk)
                self.wfile.write(chunk)
                self.wfile.flush()
                if self.path == '/slow':
                    time.sleep(0.015)
        finally:
            with cohort.lock:
                cohort.active.discard(name)


def call(cli, *arguments, ok=True, timeout=90):
    result = subprocess.run([str(cli), *map(str, arguments)], capture_output=True, timeout=timeout)
    assert (result.returncode == 0) == ok, (result.returncode, result.stdout, result.stderr)
    return result


def task_id(data):
    with contextlib.closing(sqlite3.connect(data / 'tasks.db')) as database:
        return database.execute('SELECT id FROM tasks').fetchone()[0]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cli', type=Path, required=True)
    parser.add_argument('--scanner', type=Path, required=True)
    args = parser.parse_args()
    args.cli, args.scanner = args.cli.resolve(), args.scanner.resolve()
    cohort = Cohort()
    left, right = Origin(cohort, 'left'), Origin(cohort, 'right')
    try:
        with tempfile.TemporaryDirectory(prefix='maskpilot-parallel-mirrors-') as temporary:
            root = Path(temporary)

            def download(name, first='good', second='good', *, ok=True, extra=()):
                target, data = root / name / 'final.bin', root / name / 'data'
                result = call(args.cli, *extra, left.url(first), target, data, '--mirror', right.url(second),
                     '--sha256', DIGEST, '--connections', 4, '--expected-bytes', len(DATA), ok=ok)
                if ok:
                    assert target.read_bytes() == DATA
                else:
                    assert not target.exists()
                return result

            download('overlap', 'overlap', 'overlap')
            assert cohort.overlap, 'Two independent mirror origins never had concurrent payload requests'
            for name in ('left', 'right'):
                assert any(hit[0] == name and hit[1] == '/overlap' and hit[2] > 0 for hit in cohort.hits)
            target, data = root / 'held-probe/final.bin', root / 'held-probe/data'
            try:
                standbys = [part for index in range(5)
                            for part in ('--mirror', right.url(f'heldprobe-{index}'))]
                call(args.cli, left.url('good'), target, data, *standbys,
                     '--sha256', DIGEST, '--connections', 4, timeout=6)
                assert cohort.held_probe.is_set(), 'The test never reached the held mirror probe'
                assert not cohort.release_probe.is_set(), 'The fixture released the stalled source early'
                assert target.read_bytes() == DATA
            finally:
                cohort.release_probe.set()
            small = DATA[:12345]
            for known_size in (False, True):
                before = len(cohort.hits)
                target, data = root / f'small-{known_size}/final.bin', root / f'small-{known_size}/data'
                size = ('--expected-bytes', len(small)) if known_size else ()
                call(args.cli, left.url('small'), target, data, '--mirror', right.url('heldprobe'),
                     '--sha256', hashlib.sha256(small).hexdigest(), '--connections', 4, *size)
                assert target.read_bytes() == small
                assert not any(hit[1] == '/heldprobe' for hit in cohort.hits[before:])
            before = len(cohort.hits)
            download('badtag', second='badtag')
            assert not any(hit[1] == '/badtag' and hit[3] > hit[2] for hit in cohort.hits[before:])
            for profile in ('drop', 'changed', 'short', 'norange', 'missing', 'corrupt'):
                download(profile, profile)
            download('all-corrupt', 'corrupt', 'corrupt', ok=False)
            for kind in ('http', 'socks5'):
                proxy = RecordingProxy(kind, 'mirror-fixture', 'private-fixture', mappings={
                    'parallel-left.invalid': '127.0.0.1', 'parallel-right.invalid': '127.0.0.1'})
                try:
                    target, data = root / kind / 'final.bin', root / kind / 'data'
                    before = len(cohort.hits)
                    call(args.cli, f'http://parallel-left.invalid:{left.server_port}/good', target, data,
                         '--mirror', f'http://parallel-right.invalid:{right.server_port}/good',
                         '--sha256', DIGEST, '--connections', 4, '--proxy', proxy.url(),
                         '--proxy-user', 'mirror-fixture', '--proxy-password', 'private-fixture')
                    assert target.read_bytes() == DATA
                    assert proxy.snapshot()['auth_accepted'] >= 1
                    for name in ('left', 'right'):
                        assert any(hit[0] == name and hit[3] > hit[2] for hit in cohort.hits[before:])
                finally:
                    proxy.close()
            # A local cache conflict must stop the task rather than trying more sources.
            target, data = root / 'disk/final.bin', root / 'disk/data'
            call(args.cli, left.url('good'), target, data, '--mirror', right.url('good'),
                 '--sha256', DIGEST, '--connections', 4, '--paused')
            cache = data / 'parts' / task_id(data) / 'mirrors'
            cache.parent.mkdir(parents=True, exist_ok=True)
            cache.write_bytes(b'preserve local conflict')
            call(args.cli, '--resume', task_id(data), data, ok=False)
            assert cache.read_bytes() == b'preserve local conflict' and not target.exists()
            before = len(cohort.hits)
            target, data = root / 'restart/final.bin', root / 'restart/data'
            process = subprocess.Popen([str(args.cli), left.url('slow'), str(target), str(data),
                                        '--mirror', right.url('slow'), '--sha256', DIGEST,
                                        '--connections', '4'], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            try:
                deadline = time.monotonic() + 20
                while time.monotonic() < deadline:
                    checkpoints = list(data.glob('parts/*/mirrors/striped-*/offset-*'))
                    if len([p for p in checkpoints if p.name[-1].isdigit() and p.stat().st_size]) >= 2:
                        break
                    assert process.poll() is None, process.communicate()
                    time.sleep(0.025)
                else:
                    raise AssertionError('No durable parallel checkpoints')
                process.kill()
                process.communicate(timeout=10)
            finally:
                if process.poll() is None:
                    process.kill()
                    process.communicate(timeout=10)
            assert not target.exists()
            identities = list(data.glob('parts/*/mirrors/striped-*/identity'))
            assert len(identities) == 1
            starts = {}
            for line in shared_text(identities[0]).splitlines()[2:]:
                identifier, begin, end = map(int, line.split())
                offset = identities[0].parent / f'offset-{identifier}'
                if offset.is_file():
                    prefix = int(shared_text(offset))
                    if 0 < prefix < end - begin:
                        starts[identifier] = begin + prefix
            assert starts, 'The interrupted task had no resumable committed prefix'
            before = len(cohort.hits)
            call(args.cli, '--resume', task_id(data), data)
            assert target.read_bytes() == DATA
            resumed = [hit for hit in cohort.hits[before:] if hit[1] == '/slow' and hit[2] > 0]
            assert set(starts.values()) & {hit[2] for hit in resumed}, (starts, resumed)

            target = root / 'scan/final.bin'
            record = root / 'scan/record.json'
            result = download('scan', ok=False, extra=scan_arguments(args.scanner, 'reject', record, target))
            assert record.exists(), (result.stdout, result.stderr)
            data = root / 'budget/data'
            seed(args.cli, data, 257 * 1024 + 3)
            download('budget', ok=False)
            assert usage(data)[0] == 257 * 1024 + 3
            for _, _, _, _, headers in cohort.hits:
                assert not {'Cookie', 'Authorization', 'Proxy-Authorization'} & headers.keys()
        print('PASS parallel origins, bounded standby discovery, small-file bypass, validator bounds, failover, hash refusal, proxies, filesystem refusal, crash recovery, scan and budget')
    finally:
        cohort.release_probe.set()
        cohort.both.set()
        left.close()
        right.close()


if __name__ == '__main__':
    main()
