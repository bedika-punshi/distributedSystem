#!/usr/bin/env python3
"""End-to-end test against real containers, with TLS and tokens switched on.

    python3 tests/integration_test.py [--keep]
"""
import hashlib
import os
import sys

from cluster import Cluster, wait_for

MB = 1 << 20
cluster = Cluster('blobstore-it', rest_port=18080, grpc_port=15051, tls=True)
files = {}  # what the cluster must contain


def step(text):
    print(f'-- {text}', flush=True)


def put(name, data):
    status, body = cluster.request('PUT', f'/files/{name}', data)
    assert status == 200, (name, status, body)
    files[name] = data


def check_downloads():
    for name, data in files.items():
        status, body = cluster.request('GET', f'/files/{name}')
        assert status == 200, (name, status, body[:200])
        assert body == data, f'{name}: wrong content'


def check_disks(services=('node1', 'node2', 'node3'), replicas=3):
    """Every chunk is intact on exactly the recorded nodes; nothing else exists."""
    expected = {s: {} for s in services}
    for name, data in files.items():
        metadata = cluster.json('GET', f'/metadata/{name}')
        assert metadata['checksum'] == hashlib.sha256(data).hexdigest()
        offset = 0
        for chunk in metadata['chunk_details']:
            piece = data[offset:offset + chunk['size']]
            offset += chunk['size']
            assert hashlib.sha256(piece).hexdigest() == chunk['sha256']
            assert len(chunk['nodes']) == replicas, (name, chunk)
            for node in chunk['nodes']:
                expected[node.lower()][chunk['id']] = chunk['sha256']
        assert offset == len(data)
    for service in services:
        actual = cluster.disk(service)
        assert actual == expected[service], (
            f'{service}: missing {expected[service].keys() - actual.keys()}, '
            f'unexpected {actual.keys() - expected[service].keys()}, or corrupted')
    return sum(len(chunks) for chunks in expected.values())


def settled():
    nodes = cluster.nodes().values()
    return all(n['state'] == 'UP' and not n['recovering'] and not n['draining'] for n in nodes)


def run():
    step('start the cluster (builds images)')
    cluster.up()
    wait_for('all nodes', settled)

    step('upload')
    put('empty.bin', b'')
    put('small.txt', b'hello')
    put('deleted-while-down.bin', os.urandom(6 * MB))
    put('overwritten-while-down.bin', os.urandom(9 * MB))
    put('large.bin', os.urandom(40 * MB + 123))
    status, _ = cluster.request('POST', '/upload', {'filename': 'json.txt', 'content': 'via JSON ✓'})
    assert status == 200
    files['json.txt'] = 'via JSON ✓'.encode()
    assert cluster.json('GET', '/download/json.txt')['content'] == 'via JSON ✓'
    check_downloads()
    print(f'   {check_disks()} replicas verified on disk')

    step('kill node2; reads must succeed at once and after detection')
    # A restart empties the coordinator's cache, so these reads need the nodes.
    cluster.compose('restart', 'grpc_server')
    wait_for('coordinator', settled)
    cluster.compose('kill', 'node2')
    check_downloads()
    seconds = wait_for('node2 DOWN', lambda: cluster.nodes()['Node2']['state'] == 'DOWN')
    print(f'   DOWN seen {seconds:.1f} s after the downloads finished')
    check_downloads()

    step('write, overwrite and delete while node2 is down')
    put('new-while-down.bin', os.urandom(10 * MB))
    put('overwritten-while-down.bin', os.urandom(7 * MB))
    cluster.json('DELETE', '/delete/deleted-while-down.bin')
    del files['deleted-while-down.bin']
    assert cluster.json('GET', '/stats')['pending_deletes'] > 0

    step('restart node2; it must recover without being asked')
    cluster.compose('start', 'node2')
    wait_for('recovery', lambda: cluster.nodes()['Node2']['last_recovery_ms'] >= 0 and settled())
    node = cluster.nodes()['Node2']
    print(f"   {node['last_recovery_chunks']} chunks in {node['last_recovery_ms']} ms")
    assert node['last_recovery_chunks'] >= 5
    print(f'   {check_disks()} replicas verified on disk, deleted data did not come back')
    assert cluster.request('GET', '/files/deleted-while-down.bin')[0] == 404
    assert cluster.json('GET', '/stats')['pending_deletes'] == 0

    step('kill -9 the coordinator; metadata must survive')
    cluster.compose('kill', 'grpc_server')
    cluster.compose('up', '-d', '--wait', 'rest_api')
    wait_for('coordinator', settled)
    check_downloads()

    step('corrupt a replica on disk; the scrubber must repair it')
    chunk = cluster.json('GET', '/metadata/large.bin')['chunk_details'][3]
    cluster.compose('exec', '-T', 'node1', 'sh', '-c',
                    f'printf CORRUPT | dd conv=notrunc bs=1 seek=1000 of=$(find /data/chunks -name {chunk["id"]})')
    assert cluster.disk('node1')[chunk['id']] != chunk['sha256']
    report = cluster.json('POST', '/cluster/scrub')
    assert report['corrupt_found'] == report['corrupt_repaired'] == 1, report
    check_disks()

    step('add node4, then remove node1')
    for i in range(20):
        put(f'spread-{i}.bin', os.urandom(5 * MB))
    cluster.compose('up', '-d', '--wait', 'node4')
    cluster.json('POST', '/cluster/nodes', {'name': 'Node4', 'address': 'node4:50061'})
    everyone = ('node1', 'node2', 'node3', 'node4')

    def balanced():
        try:
            return settled() and check_disks(everyone)
        except (AssertionError, KeyError):
            return False
    wait_for('rebalance', balanced, interval=1)
    print('   chunks per node:', {n: s['chunks'] for n, s in cluster.nodes().items()})
    cluster.json('DELETE', '/cluster/nodes/Node1')
    wait_for('drain', lambda: 'Node1' not in cluster.nodes() and settled())
    check_disks(('node2', 'node3', 'node4'))
    assert cluster.disk('node1') == {}
    check_downloads()

    step('security')
    for name in ('..', '..%2Fetc%2Fpasswd', 'a%5Cb', 'a..b', 'x' * 256):
        status, _ = cluster.request('PUT', f'/files/{name}', b'x')
        assert status in (400, 404, 405), (name, status)
    assert cluster.request('GET', '/stats', token='wrong')[0] == 401
    assert cluster.request('POST', '/cluster/reset', headers={'Origin': 'http://evil.example'})[0] == 403
    denied = cluster.compose('exec', '-T', '-e', 'AUTH_TOKEN=wrong', 'grpc_server',
                             './bench_client', 'stats', check=False)
    assert denied.returncode != 0 and 'invalid token' in denied.stderr, denied
    plaintext = cluster.compose('exec', '-T', '-e', 'TLS_ENABLED=false', 'grpc_server',
                                './bench_client', 'stats', check=False)
    assert plaintext.returncode != 0, 'the coordinator accepted plaintext'
    check_downloads()


if __name__ == '__main__':
    try:
        run()
        print('PASSED')
    except BaseException:
        print(cluster.compose('logs', '--tail', '60', check=False).stdout)
        raise
    finally:
        if '--keep' not in sys.argv:
            cluster.down()
