"""Playable clear DASH through the compiled native engine and owned local services."""
import argparse
import contextlib
import copy
import datetime
import hashlib
import http.server
import json
import os
from pathlib import Path
import re
import socket
import socketserver
import sqlite3
import struct
import subprocess
import sys
import tempfile
import threading
import time
import uuid
from unittest.mock import patch
from urllib.parse import urlsplit
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'support'))
from proxy_fixture import RecordingProxy
from completion_scan_test import scan_arguments
from native_budget_test import seed, usage, policy

NS = {'d': 'urn:mpeg:dash:schema:mpd:2011'}
ET.register_namespace('', NS['d'])
ROOT_COOKIE, CDN_COOKIE = 'owned_dash_root=381', 'owned_dash_cdn=927'


def tool(program, arguments, cwd=None):
    result = subprocess.run([str(program), *map(str, arguments)], cwd=cwd,
                            capture_output=True, timeout=45)
    assert result.returncode == 0, (str(program), result.stdout[-1500:], result.stderr[-1500:])
    return result.stdout


def generate(muxer, assets):
    assets.mkdir(parents=True)
    fixture = Path(__file__).resolve().parents[1] / 'fixtures/media/dash-live.h264'
    assert hashlib.sha256(fixture.read_bytes()).hexdigest() == '9191dbaff32f18f94d663565fecd23ab09516711e78973501ad84a08a9bdcc2c'
    tool(muxer, ['-hide_banner', '-loglevel', 'error', '-nostdin', '-n', '-fflags', '+genpts',
                 '-r', '10', '-i', fixture, '-f', 'lavfi', '-i', 'sine=frequency=440:sample_rate=48000',
                 '-t', '4', '-c:v', 'copy', '-c:a', 'aac', '-b:a', '64k', '-seg_duration', '1',
                 '-use_template', '1', '-use_timeline', '1', '-f', 'dash', 'stream.mpd'], cwd=assets)
    return ET.parse(assets / 'stream.mpd').getroot(), {p.name: p.read_bytes() for p in assets.iterdir() if p.suffix == '.m4s'}


def entries(template):
    result, at = [], 0
    number = int(template.get('startNumber', '1'))
    for entry in template.findall('d:SegmentTimeline/d:S', NS):
        at = int(entry.get('t', at))
        duration = int(entry.get('d'))
        for _ in range(int(entry.get('r', '0')) + 1):
            result.append((at, duration, number))
            number += 1
            at += duration
    return result


def name(pattern, identity, at=0, number=1):
    value = pattern.replace('$RepresentationID$', identity).replace('$Time$', str(at))
    return re.sub(r'\$Number%0(\d+)d\$', lambda m: str(number).zfill(int(m[1])), value).replace('$Number$', str(number))


class Origin(http.server.ThreadingHTTPServer):
    daemon_threads = True
    request_queue_size = 64

    def server_bind(self):
        # This owned numeric-loopback origin needs no reverse DNS. HTTPServer's
        # default getfqdn() can block on the runner's unrelated resolver state.
        socketserver.TCPServer.server_bind(self)
        self.server_name, self.server_port = self.server_address

    def __init__(self, files):
        self.files = {'/media/' + key: value for key, value in files.items()}
        self.requests, self.polls = [], 0
        self.manifest = None
        self.required = None
        self.bad_range = False
        self.hold_path = None
        self.held, self.release = threading.Event(), threading.Event()
        super().__init__(('127.0.0.1', 0), Handler)
        self.thread = threading.Thread(target=self.serve_forever, daemon=True)
        self.thread.start()

    def url(self, path=''):
        return f'http://127.0.0.1:{self.server_port}/{path.lstrip("/")}'

    def close(self):
        self.release.set()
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
        except (ConnectionResetError, ConnectionAbortedError, BrokenPipeError):
            pass

    def do_GET(self):
        server, path = self.server, urlsplit(self.path).path
        if path == '/stats':
            body = json.dumps({'media': sum(p.startswith('/media/') for p, _ in server.requests)}).encode()
        else:
            server.requests.append((path, dict(self.headers)))
            if server.required and self.headers.get(server.required[0]) != server.required[1]:
                self.send_error(401)
                return
            if path == '/stream.mpd':
                server.polls += 1
                body = server.manifest(server.polls)
            elif path in server.files:
                body = server.files[path]
            else:
                self.send_error(404)
                return
            if path == server.hold_path:
                server.held.set()
                server.release.wait(20)
        match = re.fullmatch(r'bytes=(\d+)-(\d+)', self.headers.get('Range', ''))
        start, end = (int(match[1]), int(match[2])) if match else (0, len(body) - 1)
        if not 0 <= start <= end < len(body):
            self.send_error(416)
            return
        self.send_response(206 if match else 200)
        self.send_header('Content-Length', str(end - start + 1))
        self.send_header('Content-Type', 'application/dash+xml' if path.endswith('.mpd') else 'application/octet-stream')
        if match:
            self.send_header('Content-Range', f'bytes {start + (1 if server.bad_range else 0)}-{end}/{len(body)}')
        self.end_headers()
        self.wfile.write(body[start:end + 1])


class Manifest:
    def __init__(self, original, files, media, mode='static'):
        self.original, self.files, self.media, self.mode = original, files, media, mode
        self.epoch = (datetime.datetime.now(datetime.timezone.utc) - datetime.timedelta(seconds=5)).isoformat()

    def __call__(self, poll):
        root = copy.deepcopy(self.original)
        dynamic = self.mode in ('rolling', 'constant', 'change-period', 'rollback') and (self.mode == 'constant' or poll < 3)
        root.set('type', 'dynamic' if dynamic else 'static')
        if dynamic:
            root.attrib.pop('mediaPresentationDuration', None)
            root.set('availabilityStartTime', self.epoch)
            root.set('minimumUpdatePeriod', 'PT0.25S')
            root.set('timeShiftBufferDepth', 'PT30S')
        root.set('publishTime', datetime.datetime.now(datetime.timezone.utc).isoformat())
        if self.mode == 'rollback' and poll > 1:
            root.set('publishTime', self.epoch)
        if self.mode == 'change-period' and poll > 1:
            root.find('d:Period', NS).set('id', 'changed')
        if self.mode == 'drm':
            ET.SubElement(root.find('d:Period/d:AdaptationSet', NS), '{' + NS['d'] + '}ContentProtection')
        if self.mode == 'audio-only':
            period = root.find('d:Period', NS)
            for adaptation in list(period):
                if adaptation.get('contentType') == 'video':
                    period.remove(adaptation)
        base = ET.Element('{' + NS['d'] + '}BaseURL')
        base.text = self.media
        root.insert(0, base)
        for representation in root.findall('.//d:Representation', NS):
            identity = representation.get('id')
            template = representation.find('d:SegmentTemplate', NS)
            values = entries(template)
            if self.mode == 'missing-audio' and representation.get('mimeType', '').startswith('audio/'):
                values = values[:1]
            if self.mode == 'rolling' and dynamic:
                values = values[:poll + 1]
            timeline = template.find('d:SegmentTimeline', NS)
            timeline.clear()
            for at, duration, _ in values:
                ET.SubElement(timeline, '{' + NS['d'] + '}S', t=str(at), d=str(duration))
            if self.mode == 'time':
                old = template.get('media')
                for at, _, number in values:
                    self.files['/media/' + f'time-{identity}-{at}.m4s'] = self.files['/media/' + name(old, identity, at, number)]
                template.set('media', 'time-$RepresentationID$-$Time$.m4s')
            if self.mode == 'fixed':
                template.remove(timeline)
                template.set('duration', template.get('timescale'))
            if self.mode == 'list':
                listing = ET.Element('{' + NS['d'] + '}SegmentList', timescale=template.get('timescale'))
                listing.append(copy.deepcopy(timeline))
                initialization = self.files['/media/' + name(template.get('initialization'), identity)]
                combined = bytearray(initialization)
                filename = f'all-{identity}.mp4'
                ET.SubElement(listing, '{' + NS['d'] + '}Initialization', sourceURL=filename,
                              range=f'0-{len(initialization) - 1}')
                for at, _, number in values:
                    content = self.files['/media/' + name(template.get('media'), identity, at, number)]
                    start = len(combined)
                    combined += content
                    ET.SubElement(listing, '{' + NS['d'] + '}SegmentURL', media=filename,
                                  mediaRange=f'{start}-{len(combined) - 1}')
                self.files['/media/' + filename] = bytes(combined)
                representation.remove(template)
                representation.append(listing)
        return ET.tostring(root)


def task(data):
    with contextlib.closing(sqlite3.connect(data / 'tasks.db')) as database:
        database.row_factory = sqlite3.Row
        return dict(database.execute('SELECT * FROM tasks').fetchone())


def exercise(cli, muxer, scanner):
    probe = muxer.with_name('ffprobe.exe' if os.name == 'nt' else 'ffprobe')
    with tempfile.TemporaryDirectory(prefix='maskpilot-dash-') as temporary:
        root = Path(temporary).resolve()
        original, files = generate(muxer, root / 'assets')
        origin, cdn = Origin(files), Origin(files)
        try:
            def call(label, *, mode='static', options=(), success=True, prefix=(), environment=None,
                     resume=None, source=None, processor=True, expected_tracks=frozenset(('audio', 'video'))):
                case = root / label
                output, data = case / 'record.mp4', case / 'data'
                origin.manifest = Manifest(original, origin.files, 'media/', mode)
                origin.polls = 0
                command = [cli, *prefix]
                command += ['--resume', resume, data] if resume else [source or origin.url('stream.mpd'), output, data, '--live-dash']
                if processor:
                    command += ['--live-muxer', muxer]
                result = subprocess.run(list(map(str, [*command, *options])), capture_output=True,
                                        timeout=65, env=environment)
                assert (result.returncode == 0) == success, (label, result.returncode, result.stdout[-1500:], result.stderr[-1500:])
                if success:
                    tool(muxer, ['-v', 'error', '-err_detect', 'explode', '-i', output, '-f', 'null', '-'])
                    streams = json.loads(tool(probe, ['-v', 'error', '-show_entries',
                        'stream=codec_type,start_time,duration', '-of', 'json', output]))['streams']
                    assert {stream['codec_type'] for stream in streams} == expected_tracks, (label, streams)
                    if expected_tracks == {'audio', 'video'}:
                        assert abs(float(streams[0].get('start_time', 0)) - float(streams[1].get('start_time', 0))) <= 0.05, (label, streams)
                    assert task(data)['state'] == 9 and task(data)['live_format'] == 2
                    return output, data, streams
                assert not output.exists(), label
                return output, data, result

            for mode in ('rolling', 'static', 'time', 'fixed', 'list'):
                output, data, streams = call(mode, mode=mode)
                assert max(float(stream.get('duration', 0)) for stream in streams) >= 3.8, (mode, streams)
                if mode == 'rolling':
                    assert origin.polls >= 3
            print('PASS native MPD refresh/static/time/fixed/list with real AVC and AAC MP4 and full decode', flush=True)
            _, _, streams = call('live-edge', mode='constant', options=('--live-duration', '1'))
            assert 2.8 <= max(float(stream.get('duration', 0)) for stream in streams) <= 3.2, streams
            call('audio-only', mode='audio-only', expected_tracks={'audio'})

            # Complete-unit size boundary: valid padding is received, never published as a partial fragment.
            padded = dict(origin.files)
            for key in list(origin.files):
                if key.startswith('/media/chunk-stream0-'):
                    origin.files[key] += struct.pack('>I4s', 600000, b'free') + b'\0' * (600000 - 8)
            _, _, streams = call('size', options=('--live-max-bytes', 1048576))
            assert 0.8 <= max(float(stream.get('duration', 0)) for stream in streams) <= 1.3, streams
            rate_data = root / 'rate/data'
            seed(cli, rate_data, 0)
            with contextlib.closing(sqlite3.connect(rate_data / 'tasks.db')) as database:
                database.execute('UPDATE download_queues SET download_limit=32768')
                database.commit()
            started = time.monotonic()
            call('rate', options=('--live-duration', '1'), success=False)
            assert time.monotonic() - started >= 0.7
            origin.files = padded
            print('PASS size keeps complete media and duration/rate boundary refuses an incomplete first unit', flush=True)

            before = len(origin.requests)
            call('missing-processor', processor=False, success=False)
            assert len(origin.requests) == before
            first_video = '/media/chunk-stream0-00002.m4s'
            saved = origin.files[first_video]
            origin.files[first_video] = saved[:-1]
            call('truncated-box', success=False)
            origin.files[first_video] = saved
            origin.bad_range = True
            call('bad-range', mode='list', success=False)
            origin.bad_range = False
            call('hash', options=('--sha256', '0' * 64), success=False)
            for mode in ('drm', 'missing-audio', 'change-period', 'rollback'):
                call(mode, mode=mode, success=False)
                if mode in ('change-period', 'rollback'):
                    assert origin.polls >= 2
            scan_output = root / 'scan/record.mp4'
            record = root / 'scan/result.json'
            call('scan', prefix=scan_arguments(scanner, 'reject', record, scan_output), success=False)
            assert record.exists() and task(root / 'scan/data')['scan_state'] == 4

            # Native strict credits are retained across policy stop and a fresh recording after restart.
            data = root / 'budget/data'
            seed(cli, data, 16384)
            _, _, result = call('budget', success=False)
            assert task(data)['state'] == 17 and usage(data) == (16384, 16384)
            identifier = task(data)['id']
            policy(data, 1048576)
            call('budget', resume=identifier)
            print('PASS missing helper/truncated/range/hash/scan refusal and exact native budget/restart', flush=True)

            environment = dict(os.environ, OWNED_DASH_COOKIE=ROOT_COOKIE)
            origin.required = ('Cookie', ROOT_COOKIE)
            cdn.required = ('Cookie', CDN_COOKIE)
            environment['MASKPILOT_MEDIA_DASH_ACCESS'] = json.dumps([dict(origin=cdn.url(), cookie=CDN_COOKIE)])
            # Use a separate call because its manifest intentionally points at a second exact origin.
            origin.manifest = Manifest(original, cdn.files, cdn.url('media/'))
            origin.polls = 0
            output, data = root / 'auth/record.mp4', root / 'auth/data'
            result = subprocess.run(list(map(str, [cli, origin.url('stream.mpd'), output, data, '--live-dash',
                '--live-muxer', muxer, '--source-cookie-env', 'OWNED_DASH_COOKIE',
                '--live-origins-env', 'MASKPILOT_MEDIA_DASH_ACCESS'])), capture_output=True, env=environment, timeout=60)
            assert result.returncode == 0, result.stderr
            assert cdn.requests and all(headers.get('Cookie') == CDN_COOKIE for _, headers in cdn.requests)
            tool(muxer, ['-v', 'error', '-i', output, '-f', 'null', '-'])
            paused = root / 'auth-paused/data'
            result = subprocess.run(list(map(str, [cli, origin.url('stream.mpd'), root / 'auth-paused/record.mp4',
                paused, '--live-dash', '--live-muxer', muxer, '--source-cookie-env', 'OWNED_DASH_COOKIE',
                '--live-origins-env', 'MASKPILOT_MEDIA_DASH_ACCESS', '--paused'])), capture_output=True, env=environment, timeout=15)
            assert result.returncode == 0 and task(paused)['state'] == 5
            before = len(origin.requests) + len(cdn.requests)
            result = subprocess.run(list(map(str, [cli, '--resume', task(paused)['id'], paused])), capture_output=True, timeout=15)
            assert result.returncode != 0 and len(origin.requests) + len(cdn.requests) == before
            for path in data.glob('tasks.db*'):
                assert ROOT_COOKIE.encode() not in path.read_bytes() and CDN_COOKIE.encode() not in path.read_bytes()
            origin.required = cdn.required = None
            print('PASS exact-origin private login is not forwarded or persisted; restart lacks authority', flush=True)

            for kind in ('http', 'socks5'):
                proxy = RecordingProxy(kind, 'dash-user', 'dash-private', mappings={'dash-source.invalid': '127.0.0.1'})
                try:
                    call(kind, source=f'http://dash-source.invalid:{origin.server_port}/stream.mpd',
                         options=('--proxy', proxy.url(), '--proxy-user', 'dash-user', '--proxy-password', 'dash-private'))
                    assert proxy.snapshot()['auth_accepted'] >= 1 and proxy.snapshot()['forwarded_bytes'] > 10000
                finally:
                    proxy.close()
            with socket.socket() as dead:
                dead.bind(('127.0.0.1', 0))
                before = len(origin.requests)
                call('route-refusal', options=('--proxy', f'http://127.0.0.1:{dead.getsockname()[1]}'), success=False)
                assert len(origin.requests) == before
            print('PASS authenticated HTTP/SOCKS5 proxy-side DNS and no selected-route direct bypass', flush=True)

            # Crash while a later complete unit is withheld. Restart re-records, never appends stale content.
            output, data = root / 'crash/record.mp4', root / 'crash/data'
            origin.manifest = Manifest(original, origin.files, 'media/')
            origin.hold_path = '/media/chunk-stream0-00003.m4s'
            process = subprocess.Popen(list(map(str, [cli, origin.url('stream.mpd'), output, data,
                '--live-dash', '--live-muxer', muxer])), stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            try:
                assert origin.held.wait(15), 'Native DASH did not request the owned held fragment'
                process.kill()
                stdout, _ = process.communicate(timeout=10)
                identifier = re.search(rb'TASK_ID ([a-f0-9]{32})', stdout)[1].decode()
            finally:
                if process.poll() is None:
                    process.kill()
                    process.communicate(timeout=10)
                origin.hold_path = None
                origin.release.set()
            assert not output.exists()
            before = sum(path == '/media/chunk-stream0-00001.m4s' for path, _ in origin.requests)
            call('crash', resume=identifier)
            assert sum(path == '/media/chunk-stream0-00001.m4s' for path, _ in origin.requests) > before
            assert not (data / 'parts' / identifier / 'live-recording.tmp').exists()
            print('PASS forced-exit restart records current DASH anew and cleans owned raw state', flush=True)
        finally:
            origin.close()
            cdn.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cli', type=Path)
    parser.add_argument('--muxer', required=True, type=Path)
    parser.add_argument('--scanner', type=Path)
    parser.add_argument('--serve', action='store_true')
    options = parser.parse_args()
    # Exercise a real bound server with DNS unavailable, including native --serve.
    with patch('socket.getfqdn', side_effect=AssertionError('Loopback fixture attempted DNS')):
        probe = Origin({})
        try:
            with socket.create_connection(probe.server_address, timeout=3) as connection:
                connection.sendall(b'GET /stats HTTP/1.0\r\nHost: fixture\r\n\r\n')
                assert b'200 OK' in connection.recv(4096)
        finally:
            probe.close()
    if options.serve:
        with tempfile.TemporaryDirectory(prefix='maskpilot-dash-native-') as temporary:
            print('Owned DASH startup: generating media', file=sys.stderr, flush=True)
            original, files = generate(options.muxer, Path(temporary).resolve() / 'assets')
            print('Owned DASH startup: binding loopback', file=sys.stderr, flush=True)
            origin = Origin(files)
            origin.manifest = Manifest(original, origin.files, 'media/', 'constant')
            try:
                print('Owned DASH startup: ready', file=sys.stderr, flush=True)
                print(json.dumps({'url': origin.url('stream.mpd')}), flush=True)
                sys.stdin.buffer.read()
            finally:
                origin.close()
    else:
        assert options.cli and options.scanner
        exercise(options.cli.resolve(), options.muxer.resolve(), options.scanner.resolve())


if __name__ == '__main__':
    main()
