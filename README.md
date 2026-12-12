# Distributed Blob Storage

A small blob storage system written in C++ to learn how chunking, replication, consistent hashing and node recovery work. It exposes a gRPC service, a REST gateway and a React dashboard.

The three storage nodes are **simulated**: each one is a separate directory (a Docker volume) managed by a single C++ server process.

## Features

- **Chunked storage:** files are split into chunks and reassembled on download (chunk size is 4 bytes, kept tiny so chunking is easy to see)
- **Replication:** each chunk is written to every live node, up to 3 copies
- **Consistent hashing:** a hash ring decides the order in which nodes are picked
- **Integrity check:** a hash of the whole file is verified after reassembly
- **LRU cache:** keeps the 5 most recently used files
- **Node recovery:** copies missing chunks back to a node from a healthy replica
- **Metadata and stats:** size, checksum, chunk IDs, replicas, cache hits and misses
- **Dashboard:** upload, download, metadata, recovery and live stats pages

## Architecture

```mermaid
flowchart LR
    UI[React dashboard :3000] -->|HTTP| API[Flask REST API :8080]
    API -->|gRPC| S[C++ gRPC server :50051]
    CLI[C++ CLI client] -->|gRPC| S
    S --> N1[(Node1)]
    S --> N2[(Node2)]
    S --> N3[(Node3)]
```

## Tech stack

C++17, gRPC, Protocol Buffers, Python (Flask), React (Vite), Docker Compose

## Getting started

```bash
git clone https://github.com/bedika-punshi/distributedSystem.git
cd distributedSystem/DistributedStorage
docker compose up --build
```

Then open http://localhost:3000. The REST API runs on http://localhost:8080.

## Try the recovery demo

`Node2` is marked as down when the server starts, on purpose.

1. Upload a file. Its chunks are written to Node1 and Node3 only.
2. Open the Recovery page and recover `Node2`.
3. The server copies the missing chunks to Node2.

## REST API

| Method | Endpoint | Purpose |
|---|---|---|
| POST | `/upload` | Upload `{"filename": "...", "content": "..."}` |
| GET | `/download/<filename>` | Download a file |
| GET | `/metadata/<filename>` | View file metadata |
| DELETE | `/delete/<filename>` | Delete a file |
| POST | `/recover/<node>` | Recover `Node1`, `Node2` or `Node3` |
| GET | `/nodes` | Node status |
| GET | `/stats` | Cluster statistics |

```bash
curl -X POST http://localhost:8080/upload \
  -H "Content-Type: application/json" \
  -d '{"filename":"a.txt","content":"helloworld"}'

curl http://localhost:8080/download/a.txt
```

## CLI client

With the server running, on a machine with gRPC and Protobuf installed:

```bash
cd storage_node
protoc -Iproto --cpp_out=grpc --grpc_out=grpc \
  --plugin=protoc-gen-grpc=$(which grpc_cpp_plugin) proto/storage.proto
make client
./grpc_client_app
```

Commands: `PUT <file> <text>`, `GET <file>`, `META <file>`, `DELETE <file>`, `RECOVER <node>`, `EXIT`

## Project structure

```
DistributedStorage/
├── storage_node/   C++ server, hashing, replication, cache, proto
├── rest_api/       Flask gateway
├── dashboard/      React UI
└── docker-compose.yml
```

## Limitations

- Nodes are directories under one process, not separate machines
- Metadata, checksums and stats are held in memory and lost on restart
- No automatic failure detection; recovery is triggered manually
- The hash ring has no virtual nodes
- With 3 nodes and 3 replicas, hashing does not change which nodes store a chunk
- Uses `std::hash`, which is not a cryptographic checksum
- Text content only through the dashboard and REST API

## Future work

- Run each node as its own service with real heartbeats
- Persist metadata
- Add virtual nodes and more storage nodes
- Use SHA-256 checksums and larger, configurable chunks
