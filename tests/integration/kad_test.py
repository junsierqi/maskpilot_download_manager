"""Independent Kad wire fixture feeding the actual native TCP transfer and public entry points."""
import argparse
import contextlib
import json
from pathlib import Path
import socketserver
import sqlite3
import struct
import subprocess
import tempfile
import threading
import uuid
import zlib

from ed2k_peer_test import running, ABC

# Independent fixed vector: canonical MD4(abc), represented as four little-endian words.
TARGET = bytes.fromhex('7a0148a452d821afe80ac15f9d72a67a')


class KadServer(socketserver.ThreadingUDPServer):
    allow_reuse_address = True
    daemon_threads = True

    def __init__(self, role, tcp):
        self.role, self.tcp = role, tcp
        self.identity = TARGET if role == 'leaf' else bytes([0x22 if role == 'router' else 0x99]) * 16
        self.next_node = None
        self.requests, self.failures = [], []
        self.wrong_only = False
        super().__init__(('127.0.0.1', 0), KadHandler)

    def handle_error(self, request, client_address):
        import sys
        self.failures.append(repr(sys.exception()))


def contact(server):
    return server.identity + struct.pack('<IHHB', 0x7f000001, server.server_address[1], server.tcp, 8)


def source_result(server, source_type=4):
    tags = (b'\x09\x01\x00\xff' + bytes([source_type]) +
            b'\x03\x01\x00\xfe' + struct.pack('<I', 0x7f000001) +
            b'\x08\x01\x00\xfd' + struct.pack('<H', server.tcp))
    return server.identity + TARGET + struct.pack('<H', 1) + b'\x55' * 16 + b'\x03' + tags


class KadHandler(socketserver.BaseRequestHandler):
    def handle(self):
        data, socket = self.request
        server = self.server
        assert len(data) >= 2 and data[0] == 0xe4
        opcode = data[1]
        server.requests.append(opcode)

        def send(op, body, compressed=False):
            socket.sendto(bytes([0xe5 if compressed else 0xe4, op]) +
                          (zlib.compress(body) if compressed else body), self.client_address)

        if opcode == 1:
            assert len(data) == 2
            contacts = contact(server.next_node) if server.next_node else b''
            body = server.identity + struct.pack('<HBH', server.tcp, 8, bool(contacts)) + contacts
            send(9, body, compressed=server.role == 'root')
        elif opcode == 0x21:
            assert len(data) == 35 and data[2] == 11 and data[3:19] == TARGET
            assert data[19:] == server.identity
            # A correctly framed but wrong-target reply must not consume the outstanding request.
            send(0x29, b'\xff' * 16 + b'\x00')
            if not server.wrong_only and server.role != 'leaf':
                contacts = contact(server.next_node) if server.next_node else b''
                send(0x29, TARGET + bytes([bool(contacts)]) + contacts)
        elif opcode == 0x34:
            assert len(data) == 28 and data[2:18] == TARGET
            assert struct.unpack_from('<HQ', data, 18) == (0, 3)
            if server.role == 'leaf' and not server.wrong_only:
                # Callback-only peers must be ignored; a later direct result is still accepted.
                send(0x3b, source_result(server, source_type=6))
                send(0x3b, source_result(server), compressed=True)
                # Source results can precede a routing reply from the same endpoint.
                send(0x29, TARGET + b'\x00')
        else:
            raise AssertionError(f'unexpected outbound Kad opcode {opcode}')


@contextlib.contextmanager
def node(role, tcp):
    with KadServer(role, tcp) as server:
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            yield server
        finally:
            server.shutdown()
            thread.join(timeout=5)
            assert not server.failures, server.failures


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--probe', type=Path, required=True)
    parser.add_argument('--cli', type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='maskpilot-kad-') as temporary, running(queue=True) as peer:
        root = Path(temporary).resolve()
        with node('leaf', peer.server_address[1]) as leaf, node('router', peer.server_address[1]) as router, \
                node('root', peer.server_address[1]) as seed:
            seed.next_node, router.next_node = router, leaf
            endpoint = f'127.0.0.1:{seed.server_address[1]}'

            def probe(name, extra=(), expect=0):
                folder = root / name
                folder.mkdir()
                target = folder / 'payload.bin'
                command = [str(args.probe.resolve()), '--url', f'ed2k://|file|a.bin|3|{ABC}|/',
                           '--destination', str(target), '--work', str(folder / 'work'),
                           '--task-id', uuid.uuid4().hex, '--timeout-ms', '20000']
                result = subprocess.run(command + list(extra), capture_output=True, text=True, timeout=28)
                assert result.returncode == expect, (result.returncode, result.stdout, result.stderr)
                answer = json.loads(result.stdout.strip().splitlines()[-1]) if result.stdout.strip() else {}
                return folder, target, answer

            folder, target, answer = probe('iterative', ['--kad-node', endpoint])
            assert target.read_bytes() == b'abc' and answer['payload'] == 3 and not answer['cleanupError']
            assert 0x21 in router.requests and 0x34 in leaf.requests, (router.requests, leaf.requests)
            print('PASS native iterative UDP lookup, compact tags, compressed replies, verified TCP bytes', flush=True)

            bootstrap = root / 'nodes.dat'
            bootstrap.write_bytes(struct.pack('<III', 0, 2, 1) + contact(seed) + b'\x00' * 9)
            _, target, _ = probe('nodes-file', ['--kad-nodes-file', str(bootstrap)])
            assert target.read_bytes() == b'abc'
            print('PASS bounded local bootstrap-file import drives native discovery', flush=True)

            folder, target, answer = probe('service', ['--kad-node', endpoint, '--service'])
            assert answer['complete'] and answer['count'] == 2
            assert target.read_bytes() == b'abc' and Path(str(target) + '.second').read_bytes() == b'abc'
            with contextlib.closing(sqlite3.connect(folder / 'work' / 'tasks.db')) as db:
                rows = db.execute('SELECT ed2k_kad_nodes FROM tasks').fetchall()
                assert len(rows) == 2 and all(row[0] == endpoint for row in rows), rows
                assert db.execute('PRAGMA user_version').fetchone()[0] == 21
            print('PASS shared service discovery, two verified tasks and persisted public endpoints', flush=True)

            target, data = root / 'cli.bin', root / 'cli-state'
            result = subprocess.run([str(args.cli.resolve()), f'ed2k://|file|a.bin|3|{ABC}|/', str(target),
                                     str(data), '--ed2k-kad', endpoint], capture_output=True, text=True, timeout=25)
            assert result.returncode == 0 and target.read_bytes() == b'abc', (result.stdout, result.stderr)
            with contextlib.closing(sqlite3.connect(data / 'tasks.db')) as db:
                assert db.execute('SELECT ed2k_kad_nodes FROM tasks').fetchone()[0] == endpoint
            print('PASS actual CLI option and normal task completion', flush=True)

            before_udp, before_tcp = len(seed.requests), peer.connections
            _, target, _ = probe('proxy-refusal', ['--kad-node', endpoint, '--proxy', 'http://127.0.0.1:1'], expect=2)
            assert not target.exists() and len(seed.requests) == before_udp and peer.connections == before_tcp
            print('PASS selected proxy refuses Kad before any direct datagram or peer', flush=True)

            seed.wrong_only = router.wrong_only = leaf.wrong_only = True
            before_tcp = peer.connections
            _, target, answer = probe('wrong-target-cancel', ['--kad-node', endpoint, '--timeout-ms', '1800'], expect=4)
            assert not target.exists() and answer['downloaded'] == 0 and peer.connections == before_tcp
            assert len(seed.requests) + len(router.requests) + len(leaf.requests) < 96
            print('PASS wrong-target replies and cancellation cannot publish or start peers', flush=True)


if __name__ == '__main__':
    main()
