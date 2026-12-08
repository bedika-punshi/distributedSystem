#ifndef METADATA_MANAGER_H
#define METADATA_MANAGER_H

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct sqlite3;

struct ChunkInfo
{
    std::string id;
    int64_t size = 0;
    std::string sha256;
    std::vector<std::string> nodes; // nodes believed to hold a replica
};

struct FileMetadata
{
    std::string filename;
    int64_t size = 0;
    std::string checksum; // SHA-256 of the whole file
    std::string timestamp;
    int64_t version = 0;  // assigned on commit; changes with every overwrite
    std::vector<ChunkInfo> chunks;
};

struct NodeRecord
{
    std::string name;
    std::string address;
    bool draining = false;
};

// File-to-chunk metadata, checksums, replica locations, delete tombstones and
// cluster membership. Persisted in SQLite (write-ahead log), served from
// memory.
//
// Thread-safe. Writers are serialised by writeMutex while they talk to SQLite
// and take the shared_mutex exclusively only to publish the result, so readers
// never wait for a disk sync.
class MetadataManager
{
public:
    // Opens or creates the database and loads it. ":memory:" is allowed.
    explicit MetadataManager(const std::string& databasePath);
    ~MetadataManager();

    // Atomically makes `file` the current version. Chunks of the previous
    // version that are not reused are tombstoned and returned.
    std::vector<ChunkInfo> commitFile(FileMetadata file);

    std::optional<FileMetadata> getMetadata(const std::string& filename) const;
    int64_t currentVersion(const std::string& filename) const; // 0 if absent

    // Atomically removes the file and tombstones every replica of its chunks.
    std::optional<FileMetadata> removeFile(const std::string& filename);
    void clear(); // removeFile for everything

    std::optional<ChunkInfo> getChunk(const std::string& chunkId) const;
    bool isLive(const std::string& chunkId) const;
    std::vector<ChunkInfo> allChunks() const;
    // Returns false if the chunk was deleted in the meantime.
    bool setChunkNodes(const std::string& chunkId,
                       const std::vector<std::string>& nodes);

    // A tombstone (chunk, node) means: this node may still hold a replica of a
    // deleted chunk. It is kept until the node confirms the deletion.
    std::vector<std::string> tombstones(const std::string& node) const;
    bool hasTombstone(const std::string& chunkId, const std::string& node) const;
    void clearTombstone(const std::string& chunkId, const std::string& node);
    size_t tombstoneCount() const;

    std::vector<NodeRecord> loadNodes() const;
    void saveNode(const NodeRecord& node);
    void forgetNode(const std::string& name);

    struct Totals { int64_t files = 0, chunks = 0, bytes = 0; };
    Totals totals() const;

private:
    struct FileEntry
    {
        int64_t size;
        std::string checksum;
        std::string timestamp;
        int64_t version;
        std::vector<std::string> chunkIds;
    };
    struct CloseDb { void operator()(sqlite3* db) const; };

    std::unique_ptr<sqlite3, CloseDb> db; // guarded by writeMutex
    mutable std::mutex writeMutex;

    mutable std::shared_mutex mutex; // guards everything below
    std::unordered_map<std::string, FileEntry> files;
    std::unordered_map<std::string, ChunkInfo> chunks;
    std::unordered_map<std::string, std::set<std::string>> tombstonesByNode;
    int64_t totalBytes = 0;
    int64_t nextVersion = 1;

    void load();
    FileMetadata assemble(const std::string& name, const FileEntry& e) const;
};

#endif
