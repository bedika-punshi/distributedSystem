#ifndef STORAGE_NODE_H
#define STORAGE_NODE_H

#include <array>
#include <cstdint>
#include <functional>
#include <shared_mutex>
#include <string>

// The on-disk chunk store of one storage node process.
//
// Chunks live in <root>/chunks/<2 hex digits>/<chunk id>. Writes go to a
// temporary file that is fsynced and renamed, so a crash never leaves a
// partially written chunk under its final name.
//
// Thread-safe, with per-chunk (striped) reader/writer locks: operations on
// different chunks do not block each other unless they share a stripe.
class StorageNode
{
public:
    enum class Result { Ok, NotFound, BadChecksum, InvalidId, IoError };

    StorageNode(std::string name, std::string path);

    const std::string& getName() const { return nodeName; }
    // Random ID of this process; lets the coordinator notice a restart.
    const std::string& getInstanceId() const { return instanceId; }

    // Verifies data against sha256 first. Storing an intact chunk again is a
    // no-op; a corrupted copy is replaced.
    Result putChunk(const std::string& id, const std::string& data,
                    const std::string& sha256);
    Result getChunk(const std::string& id, std::string& data) const;
    Result deleteChunk(const std::string& id);
    // Re-reads the chunk from disk and returns what is really there.
    Result checksumChunk(const std::string& id, std::string& sha256,
                         int64_t& size) const;

    void listChunks(const std::function<void(const std::string& id, int64_t size,
                                             int64_t ageSeconds)>& visit) const;

private:
    const std::string nodeName;
    const std::string nodePath;
    const std::string instanceId;

    mutable std::array<std::shared_mutex, 256> stripes;

    std::shared_mutex& lockFor(const std::string& id) const;
    std::string chunkDir(const std::string& id) const;
    std::string chunkPath(const std::string& id) const;
    bool writeAtomically(const std::string& id, const std::string& data) const;
};

#endif
