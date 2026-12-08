#ifndef NODE_CLIENT_H
#define NODE_CLIENT_H

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// The coordinator's view of a storage node. GrpcNodeClient talks to a real
// node; tests can substitute an in-process implementation to inject faults.
class NodeClient
{
public:
    enum class Result
    {
        Ok,
        NotFound,
        Unavailable, // unreachable or too slow; worth retrying later
        Error        // the node answered, but refused or failed
    };

    struct Entry
    {
        std::string id;
        int64_t size;
        int64_t ageSeconds;
    };

    virtual ~NodeClient() = default;

    virtual bool ping(std::string& instanceId) = 0;
    virtual Result putChunk(const std::string& id, const std::string& data,
                            const std::string& sha256) = 0;
    // A single attempt: the caller fails over to another replica instead.
    virtual Result getChunk(const std::string& id, std::string& data) = 0;
    virtual Result deleteChunk(const std::string& id) = 0;
    virtual Result checksumChunk(const std::string& id, std::string& sha256) = 0;
    virtual Result listChunks(std::vector<Entry>& chunks) = 0;
};

using NodeClientFactory = std::function<std::shared_ptr<NodeClient>(
    const std::string& name, const std::string& address)>;

#endif
