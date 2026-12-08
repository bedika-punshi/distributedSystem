#ifndef COORDINATOR_H
#define COORDINATOR_H

#include "ChecksumManager.h"
#include "Config.h"
#include "HashRing.h"
#include "HeartbeatManager.h"
#include "LRUCache.h"
#include "MetadataManager.h"
#include "NodeClient.h"
#include "StatsManager.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

struct BlobError : std::runtime_error
{
    enum class Code
    {
        InvalidArgument, NotFound, TooLarge, Unavailable, DataLoss, Conflict
    };
    BlobError(Code code, const std::string& message)
        : std::runtime_error(message), code(code) {}
    const Code code;
};

// Splits files into chunks, places them with consistent hashing, replicates
// them to the storage nodes and keeps the replicas healthy.
//
// Invariants that make concurrent operation safe:
//  * Chunks are immutable: the ID is derived from file name, position and
//    content. An overwrite creates new chunks and then switches the metadata in
//    one transaction, so readers see the old or the new version, never a mix.
//  * A replica is only deleted as garbage while holding the chunk's lock, and
//    only if the chunk is neither referenced by metadata nor pinned by a
//    running upload or download.
//  * Chunk locks are never nested, and no lock is held across a client's
//    stream.
class Coordinator
{
public:
    Coordinator(CoordinatorConfig config, const NodeClientFactory& factory);
    ~Coordinator();
    Coordinator(const Coordinator&) = delete;
    Coordinator& operator=(const Coordinator&) = delete;

    void start(); // starts the heartbeat, maintenance and scrubber threads
    void stop();

    // ---- files ----

    // Receives a file piece by piece, holding at most one chunk in memory.
    // Nothing becomes visible before commit(); a session destroyed without
    // commit() removes what it stored.
    class Upload
    {
    public:
        ~Upload();
        void append(std::string_view data);
        // Publishes the file. If expectedSha256 is given it must match.
        FileMetadata commit(const std::string& expectedSha256 = "");

    private:
        friend class Coordinator;
        Upload(Coordinator& owner, std::string filename);
        void flush();

        Coordinator& owner;
        FileMetadata file;
        std::string fileId;
        std::string buffer;
        ChecksumManager::Stream hash;
        std::vector<std::string> pinned;
        bool committed = false;
    };

    // A consistent snapshot of one file version: its chunks are not garbage
    // collected while the session exists, even if the file is overwritten.
    class Download
    {
    public:
        ~Download();
        const FileMetadata& metadata() const { return file; }
        LRUCache::Value readChunk(size_t index);

    private:
        friend class Coordinator;
        Download(Coordinator& owner, FileMetadata file)
            : owner(owner), file(std::move(file)) {}
        Coordinator& owner;
        const FileMetadata file;
    };

    std::unique_ptr<Upload> beginUpload(const std::string& filename);
    std::unique_ptr<Download> openDownload(const std::string& filename);
    void deleteFile(const std::string& filename);
    FileMetadata getFileMetadata(const std::string& filename) const;

    // ---- cluster ----

    struct RepairReport
    {
        int64_t chunksChecked = 0;
        int64_t chunksCopied = 0;
        int64_t corruptFound = 0;
        int64_t corruptRepaired = 0;
        int64_t orphansRemoved = 0;
        int64_t durationMs = 0;
        bool complete = true; // false: something failed and will be retried
    };

    struct NodeStatus
    {
        NodeRecord record;
        HeartbeatManager::Status heartbeat;
        bool recovering = false;
        int64_t lastRecoveryMs = -1; // -1: no recovery yet
        int64_t lastRecoveryChunks = 0;
        int64_t chunks = 0; // replicas recorded on this node
    };

    void addNode(const std::string& name, const std::string& address);
    // Takes the node out of the ring. It is forgotten once its chunks have been
    // re-replicated elsewhere; until then it is "draining".
    void removeNode(const std::string& name);
    std::vector<NodeStatus> nodesStatus() const;
    bool isAlive(const std::string& node) const { return heartbeat.isNodeAlive(node); }

    // Brings one node in line with the metadata: copies missing chunks to it,
    // applies missed deletes, removes orphans.
    RepairReport recoverNode(const std::string& name);
    // Verifies the checksum of every replica of every chunk and repairs.
    RepairReport scrub();
    void resetCluster(); // deletes all files

    const CoordinatorConfig& configuration() const { return config; }
    const StatsManager& stats() const { return counters; }
    const LRUCache& chunkCache() const { return cache; }
    const MetadataManager& metadata() const { return metadataManager; }

private:
    using Client = std::shared_ptr<NodeClient>;

    const CoordinatorConfig config;
    const NodeClientFactory factory;
    MetadataManager metadataManager;
    LRUCache cache;
    StatsManager counters;
    HashRing ring;

    mutable std::shared_mutex nodesMutex;
    struct Member { NodeRecord record; Client client; };
    std::map<std::string, Member> members;
    std::mutex membershipChange; // serialises addNode/removeNode

    // Per-chunk (striped) locks; see the invariants above.
    std::array<std::mutex, 1024> chunkLocks;
    std::mutex& chunkLock(const std::string& chunkId);

    std::mutex pinMutex;
    std::unordered_map<std::string, int> pins;
    void pin(const std::string& chunkId);
    void unpin(const std::string& chunkId);
    bool isPinned(const std::string& chunkId);

    // ---- background work ----
    mutable std::mutex workMutex;
    std::condition_variable workSignal;
    bool stopping = false;
    // node -> when it came back, and whether to count it as a recovery
    struct PendingRecovery
    {
        std::chrono::steady_clock::time_point since;
        bool count;
        int64_t copied = 0; // by earlier, incomplete passes
    };
    std::map<std::string, PendingRecovery> pendingRecoveries;
    std::set<std::string> pendingRepairs;
    bool rebalanceNeeded = false;
    std::multiset<std::string> recovering;
    struct LastRecovery { int64_t ms; int64_t chunks; };
    std::map<std::string, LastRecovery> lastRecoveries;

    std::mutex scrubMutex;
    std::atomic<size_t> readRotation{0};
    std::thread maintenanceThread;
    std::thread scrubThread;

    HeartbeatManager heartbeat; // last: its callbacks use everything above

    Client client(const std::string& node) const; // nullptr if unknown
    std::vector<std::string> desiredNodes(const std::string& chunkId) const;
    bool isStopping() const;

    // Appends the nodes that confirmed to `written`, also when it throws.
    void storeChunk(const ChunkInfo& chunk, const std::string& data,
                    std::vector<std::string>& written);
    LRUCache::Value readChunk(ChunkInfo chunk);

    enum class Removal { Removed, InUse, Failed };
    Removal removeIfDead(const std::string& chunkId, const std::string& node);
    void collectGarbage(const std::vector<ChunkInfo>& chunks);
    void drainTombstones(const std::string& node);

    enum class Health
    {
        Gone,       // deleted meanwhile
        Complete,
        Waiting,    // nothing more to do until a DOWN node returns
        Incomplete  // a call to a live node failed: try again soon
    };
    Health ensureChunk(const std::string& chunkId,
                       const std::vector<std::string>& alsoCheck,
                       RepairReport& report);
    RepairReport ensureChunks(const std::vector<std::string>& chunkIds,
                              const std::vector<std::string>& alsoCheck);
    bool removeOrphans(const std::string& node,
                       const std::vector<NodeClient::Entry>& inventory,
                       int64_t graceSeconds, RepairReport& report);

    void onNodeReturned(const std::string& node, HeartbeatManager::Return reason);
    RepairReport recover(const std::string& node, PendingRecovery info);
    void scheduleRepair(const std::string& chunkId);
    void rebalance();
    void maintenanceLoop();
    void scrubLoop();
};

#endif
