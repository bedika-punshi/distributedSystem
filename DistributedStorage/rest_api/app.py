from flask import Flask, request, jsonify
from flask_cors import CORS
import grpc
import storage_pb2
import storage_pb2_grpc

app = Flask(__name__)
CORS(app)
channel = grpc.insecure_channel('grpc_server:50051')
client = storage_pb2_grpc.StorageServiceStub(channel)

@app.route('/upload', methods=['POST'])
def upload():
    payload = request.get_json(force=True)
    filename = payload.get('filename')
    content = payload.get('content', '')

    if not filename:
        return jsonify({'error': 'filename is required'}), 400

    request_message = storage_pb2.FileRequest(
        filename=filename,
        content=content)

    response = client.UploadFile(request_message)
    return jsonify({
        'success': response.success,
        'message': response.message
    })

@app.route('/download/<filename>', methods=['GET'])
def download(filename):
    request_message = storage_pb2.FileName(filename=filename)
    response = client.DownloadFile(request_message)

    return jsonify({
        'filename': filename,
        'content': response.content
    })

@app.route('/metadata/<filename>', methods=['GET'])
def metadata(filename):
    request_message = storage_pb2.FileName(filename=filename)
    response = client.GetMetadata(request_message)

    if not response.success:
        return jsonify({'success': False, 'message': response.message}), 404

    return jsonify({
        'filename': response.filename,
        'size': response.size,
        'checksum': response.checksum,
        'timestamp': response.timestamp,
        'chunks': response.chunk_count,
        'replicas': list(response.replicas),
        'chunk_ids': list(response.chunk_ids)
    })

@app.route('/stats', methods=['GET'])
def stats():
    response = client.GetStats(storage_pb2.Empty())

    return jsonify({
        'uploads': response.uploads,
        'downloads': response.downloads,
        'deletes': response.deletes,
        'cache_hits': response.cache_hits,
        'cache_misses': response.cache_misses,
        'node_failures': response.node_failures,
        'node_recoveries': response.node_recoveries,
        'files_stored': response.files_stored,
        'chunks_stored': response.chunks_stored,
        'total_bytes_stored': response.total_bytes_stored
    })

@app.route('/recover/<node>', methods=['POST'])
def recover(node):
    request_message = storage_pb2.NodeName(node_name=node)
    response = client.RecoverNode(request_message)

    status_code = 200 if response.success else 500
    return jsonify({
        'success': response.success,
        'message': response.message
    }), status_code

@app.route('/delete/<filename>', methods=['DELETE'])
def delete(filename):
    request_message = storage_pb2.FileName(filename=filename)
    response = client.DeleteFile(request_message)

    status_code = 200 if response.success else 404
    return jsonify({
        'success': response.success,
        'message': response.message
    }), status_code

@app.route('/nodes', methods=['GET'])
def get_nodes():
    response = client.GetNodesStatus(storage_pb2.Empty())
    return jsonify({
        'Node1': response.node1_alive,
        'Node2': response.node2_alive,
        'Node3': response.node3_alive
    })

@app.route('/cluster/reset', methods=['POST'])
def reset_cluster():
    response = client.ResetCluster(storage_pb2.Empty())
    status_code = 200 if response.success else 500
    return jsonify({
        'success': response.success,
        'message': response.message
    }), status_code

if __name__ == '__main__':
    app.run(host='0.0.0.0', port=8080)
