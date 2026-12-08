#ifndef GRPC_NODE_CLIENT_H
#define GRPC_NODE_CLIENT_H

#include "../NodeClient.h"
#include "node.grpc.pb.h"

#include <chrono>

struct NodeClientOptions
{
    std::chrono::milliseconds rpcTimeout{3000};  // deadline of one attempt
    std::chrono::milliseconds pingTimeout{500};
    int attempts = 3;
    std::chrono::milliseconds backoff{50};       // doubles, with jitter
    std::string token;

    static NodeClientOptions fromEnv();
};

class GrpcNodeClient final : public NodeClient
{
public:
    GrpcNodeClient(std::string name, const std::string& address,
                   NodeClientOptions options);

    bool ping(std::string& instanceId) override;
    Result putChunk(const std::string& id, const std::string& data,
                    const std::string& sha256) override;
    Result getChunk(const std::string& id, std::string& data) override;
    Result deleteChunk(const std::string& id) override;
    Result checksumChunk(const std::string& id, std::string& sha256) override;
    Result listChunks(std::vector<Entry>& chunks) override;

private:
    using Call = std::function<grpc::Status(grpc::ClientContext&)>;

    const std::string name;
    const NodeClientOptions options;
    // Two connections, so heartbeats never queue behind chunk transfers.
    const std::shared_ptr<grpc::Channel> dataChannel;
    std::unique_ptr<storage::NodeService::Stub> data;
    std::unique_ptr<storage::NodeService::Stub> control;

    Result call(const char* what, int attempts, const Call& rpc) const;
};

#endif
