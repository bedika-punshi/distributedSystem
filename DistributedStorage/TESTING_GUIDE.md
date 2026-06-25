# Self-Healing Replication - Testing & Validation Guide

## Pre-Test Checklist

- [x] Build completed successfully
- [x] Both binaries created (grpc_server, grpc_client_app)
- [x] No compilation errors
- [x] All 12 files modified and integrated
- [x] Protobuf regenerated

## Test Environment Setup

### 1. Terminal Setup

```bash
# Open 3 terminals

# Terminal 1: Server
cd /Users/Apple/Desktop/untitled\ folder/DistributedStorage/storage_node

# Terminal 2: Client
cd /Users/Apple/Desktop/untitled\ folder/DistributedStorage/storage_node

# Terminal 3: File Inspection
cd /Users/Apple/Desktop/untitled\ folder/DistributedStorage/storage_node
```

## Test Scenario 1: Basic Recovery

### Step 1: Start Server
**Terminal 1:**
```bash
./grpc_server
```

**Expected Output:**
```
Node1 alive = 1
Node2 alive = 0
Node3 alive = 1
```

### Step 2: Start Client
**Terminal 2:**
```bash
./grpc_client_app
```

**Expected Output:**
```
Connected to gRPC server successfully

Enter command:
```

### Step 3: Upload Test File
**Terminal 2:**
```
PUT chunk.txt This is a test file for chunk recovery system

```

**Expected Output:**
```
File uploaded successfully
(or similar success message)
```

### Step 4: Verify Metadata
**Terminal 2:**
```
META chunk.txt

```

**Expected Output:**
```
----- METADATA -----
Filename: chunk.txt
Size: [some size]
Checksum: [some hash]
Timestamp: [date time]
Chunk count: [number]
Chunk IDs: chunk.txt.chunk_0 chunk.txt.chunk_1 ...
Replicas: Node1 Node3
```

**Key Observation**: Replicas should be Node1 and Node3 (NOT Node2, since Node2 is DOWN)

### Step 5: Verify Files on Disk
**Terminal 3:**
```bash
# Check what's on each node
ls -la Node1/ | grep chunk.txt
ls -la Node2/ | grep chunk.txt
ls -la Node3/ | grep chunk.txt
```

**Expected Output:**
```
Node1: chunk.txt.chunk_0, chunk.txt.chunk_1, etc. (✓ EXISTS)
Node2: (EMPTY - nothing found)
Node3: chunk.txt.chunk_0, chunk.txt.chunk_1, etc. (✓ EXISTS)
```

### Step 6: Trigger Recovery
**Terminal 2:**
```
RECOVER Node2

```

**Expected Output:**
```
Node2 recovered

Scanning metadata...

Restoring chunk:
chunk.txt.chunk_0

Copied from Node1 to Node2

Restoring chunk:
chunk.txt.chunk_1

Copied from Node3 to Node2

(... more chunks ...)

Recovery complete
Restored [N] chunks
```

### Step 7: Verify Recovery Success
**Terminal 3:**
```bash
ls -la Node2/ | grep chunk.txt
```

**Expected Output:**
```
chunk.txt.chunk_0
chunk.txt.chunk_1
chunk.txt.chunk_2
... (all chunks present)
```

### Validation
✅ **PASS**: All chunks now exist on Node2
❌ **FAIL**: Node2 still empty

---

## Test Scenario 2: Multiple Files Recovery

### Step 1: Upload Multiple Files
**Terminal 2:**
```
PUT file1.txt Content of file 1 here for testing purposes
PUT file2.txt Content of file 2 different content
PUT file3.txt Yet another file with different data

```

### Step 2: Verify All Files Metadata
**Terminal 2:**
```
META file1.txt
META file2.txt
META file3.txt

```

**Expected**: All show replicas=[Node1, Node3]

### Step 3: Count Chunks Before Recovery
**Terminal 3:**
```bash
ls -la Node2/ | wc -l
# Should be small number (few or no chunk files)

find Node1 -name "file*.chunk_*" | wc -l
find Node3 -name "file*.chunk_*" | wc -l
```

### Step 4: Trigger Recovery
**Terminal 2:**
```
RECOVER Node2

```

**Expected Output**:
```
Node2 recovered
Scanning metadata...

Restoring chunk:
file1.txt.chunk_0
Copied from Node1 to Node2

... (many chunk messages) ...

Recovery complete
Restored [N] chunks
```

**Key Point**: Should restore chunks from all files

### Step 5: Verify All Chunks Present
**Terminal 3:**
```bash
ls -la Node2/ | wc -l
# Should match number of chunks on Node1 and Node3

# Verify specific files
ls -la Node2/ | grep "file1\|file2\|file3"
```

**Expected Output**:
```
file1.txt.chunk_0
file1.txt.chunk_1
file2.txt.chunk_0
file2.txt.chunk_1
file3.txt.chunk_0
file3.txt.chunk_1
```

### Validation
✅ **PASS**: All file chunks present on Node2
❌ **FAIL**: Some chunks missing

---

## Test Scenario 3: Download After Recovery

### Step 1: Download Recovered File
**Terminal 2:**
```
GET file1.txt

```

**Expected Output**:
```
Content of file 1 here for testing purposes
```

### Step 2: Download Another File
**Terminal 2:**
```
GET file2.txt

```

**Expected Output**:
```
Content of file 2 different content
```

### Validation
✅ **PASS**: Files reassemble correctly from Node1,Node3,Node2
❌ **FAIL**: Files don't reassemble or corrupted

---

## Test Scenario 4: Empty Cluster Recovery

### Step 1: Delete All Files
**Terminal 2:**
```
DELETE chunk.txt
DELETE file1.txt
DELETE file2.txt
DELETE file3.txt

```

### Step 2: Attempt Recovery on Empty System
**Terminal 2:**
```
RECOVER Node2

```

**Expected Output**:
```
Node2 recovered

Scanning metadata...

No files to recover
```

### Validation
✅ **PASS**: Handles empty cluster gracefully
❌ **FAIL**: Crashes or errors out

---

## Test Scenario 5: Multiple Recoveries

### Step 1: Upload File Again
**Terminal 2:**
```
PUT recovery.txt Test recovery multiple times

```

### Step 2: First Recovery
**Terminal 2:**
```
RECOVER Node2

```

**Expected**: Chunks restored

### Step 3: Verify
**Terminal 3:**
```bash
ls -la Node2/ | grep recovery.txt
```

**Expected**: Chunks present

### Step 4: Second Recovery (Already Recovered)
**Terminal 2:**
```
RECOVER Node2

```

**Expected Output**:
```
Node2 recovered

Scanning metadata...

Recovery complete
Restored 0 chunks
```

**Key Point**: No chunks re-copied (already present)

### Validation
✅ **PASS**: Idempotent recovery (safe to run multiple times)
❌ **FAIL**: Crashes or re-copies already-present chunks

---

## Test Scenario 6: Recovery with Mixed File Sizes

### Step 1: Upload Files of Various Sizes
**Terminal 2:**
```
PUT small.txt a
PUT medium.txt This is a medium sized file with some content
PUT large.txt Lorem ipsum dolor sit amet consectetur adipiscing elit sed do eiusmod tempor incididunt ut labore et dolore magna aliqua

```

### Step 2: Check Metadata
**Terminal 2:**
```
META small.txt
META medium.txt
META large.txt

```

**Expected**: Each has different chunk_count

### Step 3: Trigger Recovery
**Terminal 2:**
```
RECOVER Node2

```

### Step 4: Verify All Chunks Present
**Terminal 3:**
```bash
ls -la Node2/
find Node2 -name "*.chunk_*" | sort
```

**Expected**: All chunk files from all sizes

### Validation
✅ **PASS**: Works with various file sizes
❌ **FAIL**: Some files don't recover completely

---

## Test Scenario 7: Recovery Idempotency

### Step 1: Initial Recovery
**Terminal 2:**
```
PUT idempotent.txt Test idempotent recovery
RECOVER Node2

```

### Step 2: Capture Chunk Count
**Terminal 3:**
```bash
find Node2 -name "idempotent.txt.chunk_*" | wc -l
# Record this number
```

### Step 3: Run Recovery Again
**Terminal 2:**
```
RECOVER Node2

```

### Step 4: Verify Chunk Count Unchanged
**Terminal 3:**
```bash
find Node2 -name "idempotent.txt.chunk_*" | wc -l
# Should be same as before
```

### Validation
✅ **PASS**: No duplicate chunks created
❌ **FAIL**: Chunks duplicated or count changed

---

## Test Scenario 8: Recovery Completeness

### Step 1: Upload Single File
**Terminal 2:**
```
PUT complete.txt This is a complete file to test if all chunks are recovered

```

### Step 2: Get Expected Chunk Count
**Terminal 2:**
```
META complete.txt

```

**Note**: Record the chunk_count

### Step 3: Run Recovery
**Terminal 2:**
```
RECOVER Node2

```

**Note**: Record the "Restored N chunks" count

### Step 4: Compare Counts
**Terminal 3:**
```bash
# Should equal the chunk_count from META
find Node2 -name "complete.txt.chunk_*" | wc -l
```

### Validation
✅ **PASS**: Restored count = expected chunk_count = actual files
❌ **FAIL**: Numbers don't match

---

## Test Scenario 9: Concurrent Operations

### Step 1: Start Long Recovery
**Terminal 2:**
```
PUT concurrent.txt This is a file for testing concurrent operations during recovery

```

### Step 2: Trigger Recovery
**Terminal 2:**
```
RECOVER Node2

```

### Step 3: During Recovery, Check Metadata
**Terminal 2** (while recovery running):
```
META concurrent.txt

```

**Expected**: Should work or timeout gracefully (depending on implementation)

### Validation
✅ **PASS**: System remains responsive
❌ **FAIL**: System hangs or crashes

---

## Performance Tests

### Test 1: Recovery Time
**Terminal 2:**
```bash
time ./grpc_client_app <<EOF
PUT perf_test.txt This is a performance test file with substantial content for timing
RECOVER Node2
EXIT
EOF
```

**Expected**: Completes in reasonable time (< 1 second for small files)

### Test 2: Large Number of Chunks
**Terminal 2:**
```
PUT many_chunks.txt AAAAAAAAAA... (very long string)
RECOVER Node2

```

**Expected**: Completes without memory issues

---

## Error Handling Tests

### Test 1: Invalid Node Name
**Terminal 2:**
```
RECOVER InvalidNode

```

**Expected**: Error message or graceful handling

### Test 2: Node Already Up
**Terminal 2:**
```
RECOVER Node1

```

**Expected**: Recovery completes (or skips since already alive)

### Test 3: All Files Deleted
**Terminal 2:**
```
DELETE all_files.txt
RECOVER Node2

```

**Expected**: Gracefully handles missing files

---

## Logging Validation

### Check Server Logs
**Terminal 1**:
Look for recovery-related output

**Expected**:
- Node marked as recovered
- File scanning progress
- Chunk restoration messages
- Recovery completion

### Check File System Changes
**Terminal 3**:
```bash
ls -la Node1/ Node2/ Node3/
```

**Expected**:
- Node1: chunks maintained
- Node2: chunks added
- Node3: chunks maintained

---

## Summary Checklist

| Test # | Scenario | Expected | Status |
|--------|----------|----------|--------|
| 1 | Basic Recovery | Chunks restored to Node2 | ⬜ |
| 2 | Multiple Files | All files recovered | ⬜ |
| 3 | Download After | Files reassemble correctly | ⬜ |
| 4 | Empty Cluster | Handles gracefully | ⬜ |
| 5 | Multiple Runs | Idempotent (0 chunks 2nd time) | ⬜ |
| 6 | Mixed Sizes | All sizes recover | ⬜ |
| 7 | Idempotency | No duplicates | ⬜ |
| 8 | Completeness | All chunks restored | ⬜ |
| 9 | Concurrency | Responsive during recovery | ⬜ |
| 10 | Performance | Completes quickly | ⬜ |

---

## Success Criteria

✅ **All tests pass**: Self-healing replication working perfectly
⚠️ **Most tests pass**: Minor issues to address
❌ **Many tests fail**: Significant debugging needed

## Debugging Tips

If tests fail:

1. **Check server logs** - Look for error messages
2. **Verify file existence** - Check Node1/Node2/Node3 directories
3. **Check metadata** - Ensure META command returns expected data
4. **Verify gRPC connection** - Ensure client can communicate with server
5. **Check permissions** - Ensure read/write access to node directories
6. **Examine output** - Look for recovery progress messages

## Next Steps After Testing

✅ If all tests pass:
- System is production ready
- Deploy to distributed environment
- Monitor recovery performance

⚠️ If some tests fail:
- Review specific test failure
- Check corresponding code section
- Add additional logging if needed
- Re-run test after fix

## Contact & Support

For implementation questions, refer to:
- SELF_HEALING_REPLICATION.md (Technical details)
- ARCHITECTURE_DIAGRAMS.md (System design)
- COMPLETE_CODE_CHANGES.md (Code modifications)
