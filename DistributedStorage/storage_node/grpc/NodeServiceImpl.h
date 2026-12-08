#ifndef NODE_SERVICE_IMPL_H
#define NODE_SERVICE_IMPL_H

#include "../Security.h"
#include "../StorageNode.h"
#include "node.grpc.pb.h"

class NodeServiceImpl final : public storage::NodeService::Service
{
public:
    NodeServiceImpl(StorageNode& node, std::string token)
        : node(node), auth(std::move(token)) {}

    grpc::Status PutChunk(grpc::ServerContext* context,
                          const storage::PutChunkRequest* request,
                          storage::PutChunkResponse* response) override;
    grpc::Status GetChunk(grpc::ServerContext* context,
                          const storage::ChunkRequest* request,
                          storage::GetChunkResponse* response) override;
    grpc::Status DeleteChunk(grpc::ServerContext* context,
                             const storage::ChunkRequest* request,
                             storage::DeleteChunkResponse* response) override;
    grpc::Status VerifyChunk(grpc::ServerContext* context,
                             const storage::ChunkRequest* request,
                             storage::VerifyChunkResponse* response) override;
    grpc::Status
    ListChunks(grpc::ServerContext* context,
               const storage::ListChunksRequest* request,
               grpc::ServerWriter<storage::ListChunksResponse>* writer) override;
    grpc::Status Ping(grpc::ServerContext* context,
                      const storage::PingRequest* request,
                      storage::PingResponse* response) override;

private:
    StorageNode& node;
    const TokenAuth auth;
};

#endif
