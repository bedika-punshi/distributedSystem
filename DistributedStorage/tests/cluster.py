"""Runs an isolated copy of the docker compose cluster for tests and benchmarks.

Standard library only. The compose project name, ports, volumes, tokens and
certificates are separate from a cluster you may be using.
"""
import json
import os
import secrets
import shutil
import subprocess
import time
import urllib.error
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


class Cluster:
    def __init__(self, project, rest_port, grpc_port, tls=False, **settings):
        self.work = os.path.join(ROOT, 'tests', '.' + project)
        self.url = f'http://127.0.0.1:{rest_port}'
        self.token = secrets.token_hex(16)
        self.compose_command = ['docker', 'compose', '-p', project, '--env-file', os.devnull,
                                '--profile', 'scale', '-f', os.path.join(ROOT, 'docker-compose.yml')]
        self.env = {
            **{k: os.environ[k] for k in ('PATH', 'HOME', 'DOCKER_HOST') if k in os.environ},
            'REST_PORT': str(rest_port), 'GRPC_PORT': str(grpc_port),
            'AUTH_TOKEN': secrets.token_hex(16), 'NODE_AUTH_TOKEN': secrets.token_hex(16),
            'REST_AUTH_TOKEN': self.token, 'TLS_ENABLED': 'true' if tls else 'false',
            'CERTS_DIR': self.work, **{k: str(v) for k, v in settings.items()},
        }

    def compose(self, *args, check=True):
        result = subprocess.run(self.compose_command + list(args), env=self.env,
                                capture_output=True, text=True)
        if check and result.returncode != 0:
            raise RuntimeError(f'docker compose {" ".join(args)} failed:\n{result.stdout}{result.stderr}')
        return result

    def up(self):
        self.down()
        os.makedirs(self.work)
        subprocess.run([os.path.join(ROOT, 'scripts', 'gen_dev_certs.sh'), self.work],
                       check=True, capture_output=True)
        self.compose('build', 'node1', 'rest_api')
        self.compose('up', '-d', '--wait', 'rest_api')

    def down(self):
        self.compose('down', '-v', '--remove-orphans')
        shutil.rmtree(self.work, ignore_errors=True)

    # ---- HTTP ----

    def request(self, method, path, body=None, headers=None, token=None):
        """Returns (status, body bytes); HTTP errors are not exceptions."""
        all_headers = {'Authorization': 'Bearer ' + (self.token if token is None else token)}
        if isinstance(body, dict):
            body = json.dumps(body).encode()
            all_headers['Content-Type'] = 'application/json'
        elif body is not None:
            all_headers['Content-Type'] = 'application/octet-stream'
        all_headers.update(headers or {})
        req = urllib.request.Request(self.url + path, data=body, method=method, headers=all_headers)
        try:
            with urllib.request.urlopen(req, timeout=120) as response:
                return response.status, response.read()
        except urllib.error.HTTPError as error:
            return error.code, error.read()

    def json(self, method, path, body=None):
        status, data = self.request(method, path, body)
        if status != 200:
            raise RuntimeError(f'{method} {path}: HTTP {status} {data[:300]!r}')
        return json.loads(data)

    def nodes(self):
        return {n['name']: n for n in self.json('GET', '/cluster/nodes')}

    # ---- ground truth ----

    def disk(self, service):
        """{chunk id: sha256} computed by sha256sum inside the node container."""
        out = self.compose('exec', '-T', service, 'sh', '-c',
                           'find /data/chunks -type f -exec sha256sum {} +').stdout
        return {path.rsplit('/', 1)[1]: digest
                for digest, path in (line.split(None, 1) for line in out.splitlines())}


def wait_for(what, condition, timeout=60, interval=0.1):
    """Waits until condition() is truthy and returns the seconds it took."""
    start = time.monotonic()
    while True:
        try:
            if condition():
                return time.monotonic() - start
        except (OSError, RuntimeError):
            pass  # a service is restarting
        if time.monotonic() - start > timeout:
            raise AssertionError(f'timed out after {timeout} s waiting for {what}')
        time.sleep(interval)
