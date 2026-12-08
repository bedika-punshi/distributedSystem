"""REST gateway: translates HTTP to the coordinator's gRPC API."""
import hashlib
import hmac
import os

import grpc
from flask import Flask, Response, jsonify, request
from flask_cors import CORS

import storage_pb2 as pb
import storage_pb2_grpc

PIECE = 1 << 20

REST_AUTH_TOKEN = os.environ.get('REST_AUTH_TOKEN', '')
ALLOWED_ORIGINS = [o.strip() for o in os.environ.get(
    'ALLOWED_ORIGINS', 'http://localhost:3000').split(',') if o.strip()]
METADATA = []
if os.environ.get('AUTH_TOKEN'):
    METADATA.append(('authorization', 'Bearer ' + os.environ['AUTH_TOKEN']))

HTTP_STATUS = {
    grpc.StatusCode.INVALID_ARGUMENT: 400,
    grpc.StatusCode.NOT_FOUND: 404,
    grpc.StatusCode.FAILED_PRECONDITION: 409,
    grpc.StatusCode.RESOURCE_EXHAUSTED: 413,
    grpc.StatusCode.UNAVAILABLE: 503,
    grpc.StatusCode.DEADLINE_EXCEEDED: 504,
}


def make_client():
    address = os.environ.get('COORDINATOR_ADDRESS', 'localhost:50051')
    if os.environ.get('TLS_ENABLED', 'false') in ('1', 'true'):
        with open(os.environ['TLS_CA_FILE'], 'rb') as f:
            credentials = grpc.ssl_channel_credentials(f.read())
        channel = grpc.secure_channel(address, credentials)
    else:
        channel = grpc.insecure_channel(address)
    return storage_pb2_grpc.StorageServiceStub(channel)


app = Flask(__name__)
CORS(app, origins=ALLOWED_ORIGINS)
client = make_client()


@app.before_request
def guard():
    if request.method == 'OPTIONS' or request.path == '/healthz':
        return None
    # CORS only hides responses. Without this check any web page could still
    # send requests such as POST /cluster/reset through the user's browser.
    origin = request.headers.get('Origin')
    if origin and origin not in ALLOWED_ORIGINS:
        return jsonify({'success': False, 'message': 'origin not allowed'}), 403
    if REST_AUTH_TOKEN and not hmac.compare_digest(
            request.headers.get('Authorization', '').encode(),
            ('Bearer ' + REST_AUTH_TOKEN).encode()):
        return jsonify({'success': False, 'message': 'missing or invalid token'}), 401
    return None


@app.errorhandler(grpc.RpcError)
def rpc_error(error):
    return jsonify({'success': False, 'message': error.details()}), \
        HTTP_STATUS.get(error.code(), 500)


def status(response):
    return jsonify({'success': response.success, 'message': response.message}), \
        200 if response.success else 500


@app.get('/healthz')
def healthz():
    return 'ok'


# ---- raw files of any size ----

@app.put('/files/<filename>')
def put_file(filename):
    if request.content_length is None:
        # Without a length a broken connection looks like the end of the file.
        return jsonify({'success': False, 'message': 'Content-Length is required'}), 411

    def parts():
        yield pb.UploadPart(header=pb.UploadHeader(filename=filename))
        digest = hashlib.sha256()
        remaining = request.content_length
        while remaining > 0:
            data = request.stream.read(min(PIECE, remaining))
            if not data:
                return  # no trailer: the coordinator discards the upload
            remaining -= len(data)
            digest.update(data)
            yield pb.UploadPart(data=data)
        yield pb.UploadPart(trailer=pb.UploadTrailer(sha256=digest.hexdigest()))

    return status(client.UploadFileStream(parts(), metadata=METADATA))


@app.get('/files/<filename>')
def get_file(filename):
    stream = client.DownloadFileStream(pb.FileName(filename=filename), metadata=METADATA)
    header = next(stream).header  # raises here, before any output, if not found

    def body():
        for part in stream:
            yield part.data

    response = Response(body(), mimetype='application/octet-stream')
    response.headers['Content-Length'] = header.size
    response.headers['X-Content-SHA256'] = header.sha256
    response.headers['Content-Disposition'] = 'attachment'
    return response


# ---- small text files as JSON ----

@app.post('/upload')
def upload():
    payload = request.get_json(force=True)
    filename = payload.get('filename')
    if not filename:
        return jsonify({'error': 'filename is required'}), 400
    return status(client.UploadFile(pb.FileRequest(
        filename=filename, content=payload.get('content', '').encode()), metadata=METADATA))


@app.get('/download/<filename>')
def download(filename):
    response = client.DownloadFile(pb.FileName(filename=filename), metadata=METADATA)
    try:
        return jsonify({'filename': filename, 'content': response.content.decode()})
    except UnicodeDecodeError:
        return jsonify({'success': False,
                        'message': 'not a text file, use GET /files/<filename>'}), 415


@app.get('/metadata/<filename>')
def metadata(filename):
    response = client.GetMetadata(pb.FileName(filename=filename), metadata=METADATA)
    if not response.success:
        return jsonify({'success': False, 'message': response.message}), 404
    return jsonify({
        'filename': response.filename,
        'size': response.size,
        'checksum': response.checksum,
        'timestamp': response.timestamp,
        'chunks': response.chunk_count,
        'replicas': list(response.replicas),
        'chunk_ids': list(response.chunk_ids),
        'chunk_details': [{
            'id': c.chunk_id, 'size': c.size, 'sha256': c.sha256, 'nodes': list(c.nodes),
        } for c in response.chunks],
    })


@app.delete('/delete/<filename>')
def delete(filename):
    return status(client.DeleteFile(pb.FileName(filename=filename), metadata=METADATA))


# ---- cluster ----

def fields(message, skip=('success', 'message')):
    return {f.name: getattr(message, f.name) for f in message.DESCRIPTOR.fields
            if f.name not in skip}


@app.get('/stats')
def stats():
    return jsonify(fields(client.GetStats(pb.Empty(), metadata=METADATA)))


@app.get('/nodes')
def get_nodes():
    response = client.GetNodesStatus(pb.Empty(), metadata=METADATA)
    return jsonify({n.name: n.state != 'DOWN' for n in response.nodes})


@app.get('/cluster/nodes')
def cluster_nodes():
    response = client.GetNodesStatus(pb.Empty(), metadata=METADATA)
    return jsonify([fields(n, skip=()) for n in response.nodes])


@app.post('/cluster/nodes')
def add_node():
    payload = request.get_json(force=True)
    return status(client.AddNode(pb.NodeAddress(
        node_name=payload.get('name', ''), address=payload.get('address', '')),
        metadata=METADATA))


@app.delete('/cluster/nodes/<node>')
def remove_node(node):
    return status(client.RemoveNode(pb.NodeName(node_name=node), metadata=METADATA))


@app.post('/cluster/scrub')
def scrub():
    return jsonify(fields(client.RunScrub(pb.Empty(), metadata=METADATA), skip=()))


@app.post('/recover/<node>')
def recover(node):
    return status(client.RecoverNode(pb.NodeName(node_name=node), metadata=METADATA))


@app.post('/cluster/reset')
def reset_cluster():
    return status(client.ResetCluster(pb.Empty(), metadata=METADATA))


if __name__ == '__main__':
    app.run(host='127.0.0.1', port=8080)
