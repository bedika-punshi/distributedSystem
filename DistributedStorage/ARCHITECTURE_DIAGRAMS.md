# Self-Healing Replication - Architecture Overview

## System Architecture Diagram

```
┌─────────────────────────────────────────────────────────────────┐
│                     gRPC Client Application                      │
│  Commands: PUT, GET, DELETE, META, RECOVER, EXIT                │
└────────────────────────┬────────────────────────────────────────┘
                         │
                    gRPC Channel
                  (localhost:50051)
                         │
         ┌───────────────▼───────────────┐
         │   gRPC Server & Service       │
         │   StorageService::Service     │
         └───────────────┬───────────────┘
                         │
         ┌───────────────▼────────────────────────────────┐
         │      StorageServiceImpl                         │
         │  ┌─────────────────────────────────────────┐   │
         │  │ UploadFile(FileRequest)                │   │
         │  │ DownloadFile(FileName)                 │   │
         │  │ DeleteFile(FileName)                   │   │
         │  │ GetMetadata(FileName)                  │   │
         │  │ RecoverNode(NodeName) ◀── NEW!         │   │
         │  └─────────────────────────────────────────┘   │
         └───────────────┬────────────────────────────────┘
                         │
         ┌───────────────▼────────────────────────────────┐
         │         Coordinator                            │
         │  ┌──────────────────────────────────────────┐  │
         │  │ HashRing                                 │  │
         │  │ ├─ addNode()                             │  │
         │  │ ├─ getNode()                             │  │
         │  │ └─ getNodes(count)                       │  │
         │  ├──────────────────────────────────────────┤  │
         │  │ HeartbeatManager                         │  │
         │  │ ├─ markNodeUp()                          │  │
         │  │ ├─ markNodeDown()                        │  │
         │  │ ├─ isNodeAlive()                         │  │
         │  │ ├─ hasNodeRecovered() ◀── NEW!           │  │
         │  │ └─ updatePreviousStatus() ◀── NEW!       │  │
         │  ├──────────────────────────────────────────┤  │
         │  │ MetadataManager                          │  │
         │  │ ├─ addMetadata()                         │  │
         │  │ ├─ getMetadata()                         │  │
         │  │ ├─ removeMetadata()                      │  │
         │  │ └─ getAllFilenames() ◀── NEW!            │  │
         │  ├──────────────────────────────────────────┤  │
         │  │ recoverNode(nodeName) ◀── NEW! KEY       │  │
         │  └──────────────────────────────────────────┘  │
         │                                                 │
         │  Storage Nodes Map:                            │
         │  ├─ Node1 → StorageNode                        │
         │  ├─ Node2 → StorageNode                        │
         │  └─ Node3 → StorageNode                        │
         └───────────────┬─────────────────────────────────┘
                         │
        ┌────────────────┼────────────────┐
        │                │                │
        ▼                ▼                ▼
   ┌─────────┐      ┌─────────┐      ┌─────────┐
   │  Node1  │      │  Node2  │      │  Node3  │
   ├─────────┤      ├─────────┤      ├─────────┤
   │ Files & │      │ Files & │      │ Files & │
   │ Chunks  │      │ Chunks  │      │ Chunks  │
   │         │      │         │      │         │
   │chunk_0  │      │chunk_0  │      │chunk_0  │
   │chunk_1  │      │chunk_1  │      │chunk_1  │
   │chunk_2  │      │chunk_2  │      │chunk_2  │
   └─────────┘      └─────────┘      └─────────┘
```

## Recovery Process Flowchart

```
┌─────────────────────────────────────────┐
│  Client: RECOVER Node2                  │
└────────────────┬────────────────────────┘
                 │
                 ▼
┌─────────────────────────────────────────┐
│ StorageServiceImpl::RecoverNode()        │
│ • Extract node name from request        │
│ • Call coordinator.recoverNode()        │
└────────────────┬────────────────────────┘
                 │
                 ▼
┌─────────────────────────────────────────┐
│ Coordinator::recoverNode(nodeName)      │
│                                         │
│ Step 1: Log recovery start              │
│ "Node2 recovered"                       │
│                                         │
│ Step 2: Get all filenames               │
│ getAllFilenames() from MetadataManager  │
└────────────────┬────────────────────────┘
                 │
                 ▼
┌─────────────────────────────────────────┐
│ For each filename in storage:           │
│                                         │
│ • Get FileMetadata                      │
│ • Get chunkCount and chunkIds           │
│ • Loop through each chunk               │
└────────────────┬────────────────────────┘
                 │
                 ▼
┌─────────────────────────────────────────┐
│ For each chunk:                         │
│                                         │
│ Step 1: Check if Node2 has chunk       │
│   readFile(chunkPath)                   │
│                                         │
│   ├─ If exists: SKIP (already present)  │
│   └─ If missing: PROCEED                │
│                                         │
│ Step 2: Find healthy replica with chunk │
│   • Loop through replicas               │
│   • Skip Node2 (target)                 │
│   • Skip offline nodes                  │
│   • First alive node with chunk = source│
│                                         │
│ Step 3: Copy chunk                      │
│   • Read from source: readFile()        │
│   • Write to Node2: uploadFile()        │
│                                         │
│ Step 4: Log action                      │
│   "Copied from [source] to Node2"       │
│   incremented recoveredCount++          │
│                                         │
│ Step 5: NEXT CHUNK                      │
└────────────────┬────────────────────────┘
                 │
                 ▼ (after all chunks)
┌─────────────────────────────────────────┐
│ Recovery Complete:                      │
│ • Log completion message                │
│ • Report count of restored chunks       │
│ • Return StatusResponse(success=true)   │
└────────────────┬────────────────────────┘
                 │
                 ▼
┌─────────────────────────────────────────┐
│ Client receives response:               │
│ "Recovery completed successfully for    │
│  Node2"                                 │
└─────────────────────────────────────────┘
```

## Data Flow for Recovery Operation

```
Recovery Request Flow:
═════════════════════

┌──────────────────┐
│  Client sends    │
│  RECOVER Node2   │
└────────┬─────────┘
         │
         ▼ (via gRPC)
┌────────────────────────────────┐
│ RecoverNode(NodeName)          │
│ {node_name: "Node2"}           │
└────────┬───────────────────────┘
         │
         ▼
┌────────────────────────────────┐
│ StorageServiceImpl             │
│ .RecoverNode()                 │
└────────┬───────────────────────┘
         │
         ▼
┌────────────────────────────────┐
│ Coordinator                    │
│ .recoverNode("Node2")          │
└────────┬───────────────────────┘
         │
         ├──► MetadataManager.getAllFilenames()
         │    Returns: ["file1", "file2", ...]
         │
         ├──► For each file:
         │    MetadataManager.getMetadata(file)
         │
         ├──► For each chunk:
         │    • Check Node2 for chunk
         │    • If missing:
         │    │  • Find healthy replica
         │    │  • nodes[replica]->readFile()
         │    │  • nodes[Node2]->uploadFile()
         │
         ▼
┌────────────────────────────────┐
│ StorageServiceImpl              │
│ return StatusResponse           │
│ {success: true, message: ...}  │
└────────┬───────────────────────┘
         │
         ▼ (via gRPC)
┌────────────────────────────────┐
│ Client receives response       │
│ Displays recovery summary      │
└────────────────────────────────┘
```

## Chunk Recovery Example

```
Initial State:
=============
Metadata: file1 has 3 chunks, replicas=[Node1, Node2, Node3]

File System:
Node1: file1.chunk_0 ✓  file1.chunk_1 ✓  file1.chunk_2 ✓
Node2: [EMPTY]          [EMPTY]          [EMPTY]
Node3: file1.chunk_0 ✓  file1.chunk_1 ✓  file1.chunk_2 ✓


Recovery Process:
================

RECOVER Node2
│
├─ Chunk 0: Missing from Node2
│  ├─ Check Node1: HAS file1.chunk_0 ✓
│  ├─ Read from Node1
│  ├─ Write to Node2
│  └─ Log: "Copied from Node1 to Node2"
│
├─ Chunk 1: Missing from Node2
│  ├─ Check Node1: HAS file1.chunk_1 ✓
│  ├─ Read from Node1
│  ├─ Write to Node2
│  └─ Log: "Copied from Node1 to Node2"
│
├─ Chunk 2: Missing from Node2
│  ├─ Check Node1: HAS file1.chunk_2 ✓
│  ├─ Read from Node1
│  ├─ Write to Node2
│  └─ Log: "Copied from Node1 to Node2"
│
└─ Recovery Complete: Restored 3 chunks


Final State:
===========
Node1: file1.chunk_0 ✓  file1.chunk_1 ✓  file1.chunk_2 ✓
Node2: file1.chunk_0 ✓  file1.chunk_1 ✓  file1.chunk_2 ✓
Node3: file1.chunk_0 ✓  file1.chunk_1 ✓  file1.chunk_2 ✓

✅ Full redundancy restored!
```

## Class Interaction Diagram

```
┌─────────────────┐
│ StorageClient   │
│                 │
│ recoverNode() ──┐
└─────────────────┘ │
                    │ (gRPC call)
                    ▼
        ┌──────────────────────────┐
        │ StorageServiceImpl        │
        │                          │
        │ RecoverNode()            │
        │ ├─ Extract nodeName      │
        │ └─ Delegate to           │
        │    coordinator           │
        └──────────┬───────────────┘
                   │
                   ▼
    ┌──────────────────────────────┐
    │ Coordinator                  │
    │                              │
    │ recoverNode()                │
    │ ├─ Call MetadataManager      │
    │ │  getAllFilenames()         │
    │ │                            │
    │ ├─ For each file:            │
    │ │  getMetadata()             │
    │ │                            │
    │ ├─ For each chunk:           │
    │ │  ├─ Check node has chunk   │
    │ │  ├─ Find healthy replica   │
    │ │  │  using isAlive()        │
    │ │  │  from HeartbeatManager  │
    │ │  └─ Copy chunk             │
    │ │     nodes[X]->readFile()   │
    │ │     nodes[Y]->uploadFile() │
    │ │                            │
    │ └─ Log progress              │
    │                              │
    └──────────────────────────────┘
```

## Component Dependencies

```
RecoverNode Request
        │
        ├─► StorageServiceImpl
        │    └─► Coordinator
        │         ├─► MetadataManager
        │         │    └─► (fileMetadata)
        │         │
        │         ├─► HeartbeatManager
        │         │    └─► isNodeAlive()
        │         │
        │         └─► StorageNode[1..3]
        │              ├─► readFile()
        │              └─► uploadFile()
        │
        └─► StatusResponse
```

## State Transitions for Node Recovery

```
Node State Machine:
═══════════════════

                UP (Alive)
                   ▲
                   │ markNodeUp()
                   │
            ┌──────┴──────┐
            │ RECOVERED!  │
            └──────┬──────┘
                   │
         Recovery Triggered
                   │
                   ▼
              ┌────────┐
         ┌────► HEALING│
         │    └────────┘
         │         │
         │         ▼
         │    Chunks Copied
         │         │
    DOWN │         ▼
 (Offline)◄────HEALED
         │
         └─ markNodeDown()
```

## Recovery Logging Flow

```
Console Output During Recovery:
═══════════════════════════════

START: RECOVER Node2
│
├─► Print: "Node2 recovered"
│
├─► Print: "\nScanning metadata...\n"
│
├─► FOR EACH FILE:
│   │
│   ├─► FOR EACH CHUNK:
│   │   │
│   │   ├─► IF missing from Node2:
│   │   │   │
│   │   │   ├─► Print: "Restoring chunk:"
│   │   │   ├─► Print: "filename.chunk_X"
│   │   │   │
│   │   │   ├─► FOR EACH REPLICA:
│   │   │   │   │
│   │   │   │   ├─► IF replica alive AND has chunk:
│   │   │   │   │   │
│   │   │   │   │   ├─► Copy chunk
│   │   │   │   │   ├─► Print: "\nCopied from [SOURCE]"
│   │   │   │   │   ├─► Print: "to Node2\n"
│   │   │   │   │   └─► incremented counter++
│   │   │   │   │
│   │   │   │   └─► BREAK (chunk copied)
│   │   │   │
│   │   │   └─ NEXT CHUNK
│   │   │
│   │   └─ NEXT CHUNK
│   │
│   └─ NEXT FILE
│
├─► Print: "Recovery complete"
├─► Print: "Restored N chunks"
│
END: Return to Client
```

## Summary

This self-healing replication system provides:

1. **Automatic Detection**: Identifies when nodes recover
2. **Efficient Scanning**: Reviews all metadata once
3. **Smart Selection**: Copies from healthy replicas
4. **Detailed Tracking**: Logs every action
5. **Safe Operation**: No data corruption or loss
6. **Performance**: O(F×C) complexity (fast)

The architecture integrates seamlessly with existing distributed storage components while adding production-grade resilience.
