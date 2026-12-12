# Distributed Blob Storage

A replicated blob store in C++17. A coordinator splits files into chunks, places
them on storage nodes with consistent hashing and keeps the replicas healthy.
Nodes are separate processes that talk gRPC. A Flask gateway and a React
dashboard sit on top.

It is a learning project, not a production system; see
[Known limitations](#known-limitations).

## Architecture

```mermaid
flowchart LR
  browser[React dashboard] -->|HTTP| rest[Flask REST gateway]
  curl[curl] -->|HTTP| rest
  cli[C++ client] -->|gRPC| coord
  rest -->|gRPC| coord
  subgraph coord [Coordinator: grpc_server]
    ring[Hash ring]
    cache[LRU chunk cache]
    hb[Heartbeats]
    heal[Recovery, rebalance, scrubber]
    db[(SQLite metadata)]
  end
  coord -->|NodeService gRPC| n1[node1] --> d1[(volume)]
  coord -->|NodeService gRPC| n2[node2] --> d2[(volume)]
  coord -->|NodeService gRPC| n3[node3] --> d3[(volume)]
```

| Part | Where (`DistributedStorage/`) |
|---|---|
| Coordinator logic | `storage_node/Coordinator.cpp` |
| Hash ring (MurmurHash3, virtual nodes) | `storage_node/HashRing.cpp`, `Murmur3.cpp` |
| Failure detector | `storage_node/HeartbeatManager.cpp` |
| Metadata, checksums, tombstones, membership | `storage_node/MetadataManager.cpp` |
| Chunk cache | `storage_node/LRUCache.cpp` |
| On-disk chunk store of a node | `storage_node/StorageNode.cpp` |
| TLS and tokens | `storage_node/Security.cpp` |
| Environment settings | `storage_node/Config.cpp` |
| gRPC services and node client | `storage_node/grpc/`, `storage_node/proto/` |
| Executables: coordinator, node, CLI, load generator | `storage_node/grpc_server.cpp`, `node_server.cpp`, `grpc_client_main.cpp`, `bench_client.cpp` |
| REST gateway, dashboard | `rest_api/`, `dashboard/` |
| Unit tests, integration test | `storage_node/tests/`, `tests/` |
| Setup, test and benchmark scripts | `scripts/` |

**Write.** The file is cut into chunks (4 MiB by default). A chunk's ID is derived
from the file name, its position and its SHA-256, so repeating an upload is
idempotent and chunks are never modified in place. Each chunk is sent in parallel
to the first *replication factor* nodes on the ring that are not DOWN, and fsynced
there. When at least *write quorum* replicas of every chunk are confirmed, one
SQLite transaction makes the new version visible.

**Read.** Chunks come from the cache or from any replica. Every chunk read from a
node is checked against its SHA-256; on an error, timeout or mismatch the next
replica is tried, and bad replicas are repaired in the background. A download sees
one version of the file even if it is overwritten or deleted meanwhile.

## Running it

You need Docker with Compose, and OpenSSL for the setup script.

```sh
cd DistributedStorage
scripts/dev_setup.sh            # once: random tokens in .env, dev certificates
docker compose up -d --build
```

Dashboard: <http://localhost:3000>. REST API: <http://localhost:8080>. All ports are
bound to 127.0.0.1. The dashboard has pages for upload, download, file metadata,
node recovery and cluster statistics.

```sh
curl -T big.iso localhost:8080/files/big.iso          # upload, any size up to the limit
curl -o copy.iso localhost:8080/files/big.iso         # download
curl localhost:8080/metadata/big.iso                  # chunks, checksums, locations
curl -X DELETE localhost:8080/delete/big.iso
curl localhost:8080/cluster/nodes                     # heartbeat state
curl localhost:8080/stats                             # includes the cache hit rate
curl -X POST localhost:8080/cluster/scrub             # verify all replicas now
docker compose exec grpc_server ./grpc_client_app     # interactive gRPC client
```

If `REST_AUTH_TOKEN` is set, add `-H "Authorization: Bearer $REST_AUTH_TOKEN"` to
every request; the dashboard has a field for the token.

The gRPC client reads commands from standard input: `PUT`, `GET`, `PUTFILE`,
`GETFILE`, `DELETE`, `META`, `NODES`, `STATS`, `RECOVER`, `ADDNODE`, `REMOVENODE`,
`SCRUB` and `EXIT`. It prints them all on start.

Watch a failure: `docker compose kill node2`, use the cluster, then
`docker compose start node2` and look at `docker compose logs -f grpc_server`.

Add a node at runtime:

```sh
docker compose --profile scale up -d node4
curl localhost:8080/cluster/nodes -H 'Content-Type: application/json' \
     -d '{"name": "Node4", "address": "node4:50061"}'
curl -X DELETE localhost:8080/cluster/nodes/Node1     # drain and remove one
```

### Building without Docker

The C++ code needs CMake, a C++17 compiler, gRPC and Protobuf (with `protoc` and
the gRPC plugin), OpenSSL and SQLite; GoogleTest is optional and builds the tests.
On Ubuntu 24.04 the package list is in `storage_node/Dockerfile`.

```sh
cd DistributedStorage/storage_node
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

This builds `grpc_server` (coordinator), `node_server`, `grpc_client_app` and
`bench_client`. Without `NODES`, the coordinator expects three nodes on
`localhost:50061` to `50063`.

## REST API

The gateway translates HTTP to the coordinator's gRPC API. Errors are JSON
`{"success": false, "message": ...}` with a matching status: 400 invalid name,
404 not found, 409 precondition failed, 413 too large, 503 too few nodes, 504
timeout.

| Method and path | What it does |
|---|---|
| `PUT /files/<name>` | Streams the body into the cluster. `Content-Length` is required (411 without it) |
| `GET /files/<name>` | Streams the file back, with `Content-Length` and `X-Content-SHA256` |
| `POST /upload` | Small text file as JSON: `{"filename": ..., "content": ...}` |
| `GET /download/<name>` | Small text file as JSON; 415 if it is not UTF-8 |
| `GET /metadata/<name>` | Size, SHA-256, timestamp, and every chunk with its checksum and nodes |
| `DELETE /delete/<name>` | Deletes a file |
| `GET /stats` | Files, bytes, cache hit rate, failures, recoveries, corruptions repaired and more |
| `GET /cluster/nodes` | Every node: address, UP/SUSPECT/DOWN, missed heartbeats, last seen, recovering, draining |
| `GET /nodes` | Short form: node name to `true` unless DOWN |
| `POST /cluster/nodes` | Adds a node: `{"name": ..., "address": "host:port"}` |
| `DELETE /cluster/nodes/<node>` | Moves a node's chunks away, then removes it |
| `POST /recover/<node>` | Runs recovery for a node now |
| `POST /cluster/scrub` | Verifies all replicas now and returns a report |
| `POST /cluster/reset` | **Deletes every file** and all chunks on reachable nodes |
| `GET /healthz` | Liveness check, needs no token |

## Configuration

Everything is set with environment variables; with Compose, put them in `.env`.
Invalid values stop the process at startup.

| Variable | Default | Meaning |
|---|---|---|
| `AUTH_TOKEN` | – | Token clients need for the coordinator. Empty: no authentication |
| `NODE_AUTH_TOKEN` | – | Token the coordinator needs for the nodes. Empty: no authentication |
| `REST_AUTH_TOKEN` | empty | Token for the REST gateway. Empty: the gateway is open |
| `ALLOWED_ORIGINS` | `http://localhost:3000,`<br>`http://127.0.0.1:3000` | Web origins that may use the gateway |
| `TLS_ENABLED` | `false` | Encrypt all gRPC connections |
| `TLS_CERT_FILE`, `TLS_KEY_FILE`, `TLS_CA_FILE` | set by Compose | PEM files |
| `NODES` | set by Compose | Initial members, `Name=host:port,...`. Later changes are kept in the metadata database |
| `METADATA_DB` | `metadata.db` | SQLite file |
| `REPLICATION_FACTOR` | 3 | Replicas per chunk; may be smaller than the number of nodes |
| `WRITE_QUORUM` | 2 (1 if the factor is 1) | Replicas needed for a write to succeed |
| `VIRTUAL_NODES` | 128 | Ring points per node. Same value for the life of a cluster, or run a scrub after changing it |
| `CHUNK_SIZE_BYTES` | 4194304 | At most 32 MiB |
| `MAX_FILE_SIZE_BYTES` | 1073741824 | |
| `CACHE_MAX_BYTES` | 268435456 | 0 disables the cache |
| `HEARTBEAT_INTERVAL_MS` | 1000 | |
| `HEARTBEAT_TIMEOUT_MS` | 500 | |
| `HEARTBEAT_MAX_MISSES` | 3 | Consecutive misses until a node is DOWN |
| `NODE_RPC_TIMEOUT_MS` | 3000 | Deadline per attempt |
| `NODE_RPC_ATTEMPTS` | 3 | Attempts for everything except reads, which switch replicas instead |
| `READ_ROUNDS` | 3 | Passes over all replicas before a read fails |
| `RETRY_BACKOFF_MS` | 50 | First pause between attempts; doubles each time |
| `MAINTENANCE_INTERVAL_MS` | 5000 | Retry interval for unfinished background work |
| `SCRUB_INTERVAL_SECONDS` | 3600 | 0 disables the periodic scrubber |
| `ORPHAN_GRACE_SECONDS` | 600 | Minimum age before an unknown chunk is removed |
| `RECOVERY_PARALLELISM` | 4 | Chunks repaired at the same time |
| `NODE_NAME`, `NODE_PORT`, `NODE_PATH` | `Node1`, 50061, name | Storage node identity |
| `COORDINATOR_PORT` | 50051 | |
| `REST_PORT`, `GRPC_PORT`, `DASHBOARD_PORT` | 8080, 50051, 3000 | Host ports used by Compose |

## Failure and recovery

| Event | What happens |
|---|---|
| A node misses a heartbeat | SUSPECT: still used, but other replicas are preferred |
| It misses `HEARTBEAT_MAX_MISSES` in a row | DOWN: skipped. With spare nodes, the next one on the ring takes its writes |
| A replica does not answer a read | The next replica is tried within the same request |
| A DOWN node answers again, or a node restarted between two heartbeats | Automatic recovery: missed deletes are applied, orphans removed, missing chunks copied from intact replicas, stand-in copies handed back. `RecoverNode` does the same on demand |
| A file is deleted while a node is down | A persistent tombstone per replica is kept until that node confirms the deletion, so the data does not come back |
| A replica is corrupted on disk | Found by the next read that uses it or by the scrubber, and rewritten from an intact one |
| All replicas of a chunk are bad | The read fails with `DATA_LOSS`; wrong data is never returned |
| Too few nodes for the write quorum | The upload fails with `UNAVAILABLE`; the previous version stays |
| A node is added or removed | Only chunks whose owners changed are copied. An old replica is dropped after all new owners have a verified copy |
| The coordinator is killed | Committed files, tombstones and membership are reloaded from SQLite; unfinished uploads become orphans and are collected |

## Security

- File names are validated (no separators, `..`, control characters; 255 bytes at
  most) and never used as paths. Nodes only accept chunk IDs made of `[0-9a-f_]`.
- Tokens are checked by every gRPC method. On the client side this is a gRPC
  interceptor. On the server side it is a guard called by every handler, because
  interceptors of gRPC's synchronous C++ API cannot prevent a handler from running.
  A test calls every method of both services without a valid token.
- Without TLS, tokens travel in clear text. `scripts/gen_dev_certs.sh` creates a
  private CA and a certificate for development.
- The gateway rejects browser requests from unknown origins. If `REST_AUTH_TOKEN`
  is empty, anyone who can reach its port can use it.

## Tests

```sh
cd DistributedStorage
scripts/test.sh                    # GoogleTest suites
scripts/test.sh asan               # Address-, Leak- and UndefinedBehaviorSanitizer
scripts/test.sh tsan               # ThreadSanitizer
python3 tests/integration_test.py  # real containers: kill, recover, corrupt, rebalance
python3 scripts/benchmark.py       # rewrites BENCHMARKS.md
```

All of them run in containers and do not touch a cluster you have running. The
integration test hashes every chunk with `sha256sum` inside the node containers
instead of trusting the coordinator. GitHub Actions is configured to run
everything except the benchmark.

ThreadSanitizer does not cover the `GrpcTest` suite: Ubuntu's gRPC library is not
instrumented, which makes every call look like a race. The coordinator and all
other components are covered by tests that do not need gRPC.

## What I measured

On one laptop (Apple M1 Pro, Docker Desktop with 8 CPUs and 7.8 GiB), with the
coordinator, three nodes and the load generator all on that machine, replication
factor 3, no TLS:

| | Clients | p50 | p95 | p99 | Throughput |
|---|---:|---:|---:|---:|---:|
| Upload 1 MiB | 16 | 46.4 ms | 75.3 ms | 123.3 ms | 332 MB/s |
| Read 1 MiB, not cached | 16 | 15.5 ms | 25.6 ms | 29.9 ms | 1029 MB/s |
| Read 64 KiB, not cached | 16 | 2.3 ms | 3.7 ms | 4.7 ms | 6429 requests/s |
| Read 64 KiB, cached | 16 | 1.4 ms | 2.2 ms | 3.4 ms | 10614 requests/s |

After a node lost its disk and was killed, all 160 downloads made while it was
down succeeded. Once it was back, 256 chunks (1 GiB) were restored automatically in
1.96 to 2.60 s over five rounds, counted from its first answered heartbeat.

There is no real network in this setup. [BENCHMARKS.md](DistributedStorage/BENCHMARKS.md)
has all results, the method and the caveats.

## Known limitations

- **The coordinator is a single point of failure.** There is one, without a standby
  or consensus. While it is down nothing can be read or written. Losing its SQLite
  file loses the mapping from files to chunks; a coordinator started with an empty
  database treats the existing chunks as orphans and removes them after the grace
  period. Back up the metadata volume.
- All data flows through the coordinator, so its CPU and network limit throughput.
- A node that stays DOWN is not replaced automatically. Its chunks have fewer
  replicas until it returns or is removed with `RemoveNode`.
- A write that reached only the quorum has fewer replicas until it is repaired.
  With the default quorum of 2, losing both of those nodes' disks first loses data.
- All metadata is also held in memory.
- One token for all clients: no users, permissions or rate limits. TLS
  authenticates servers only. Data is not encrypted on disk.
- No listing of files, range reads, resumable uploads or deduplication.
- The dashboard container runs the Vite development server.
