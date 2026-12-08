#include "NodeServiceImpl.h"

using namespace std;
using grpc::ServerContext;
using grpc::Status;
using grpc::StatusCode;

static Status toStatus(StorageNode::Result result)
{
    switch(result)
    {
    case StorageNode::Result::Ok:          return Status::OK;
    case StorageNode::Result::NotFound:    return {StatusCode::NOT_FOUND, "no such chunk"};
    case StorageNode::Result::BadChecksum: return {StatusCode::DATA_LOSS, "checksum mismatch"};
    case StorageNode::Result::InvalidId:   return {StatusCode::INVALID_ARGUMENT, "invalid chunk id"};
    case StorageNode::Result::IoError:     break;
    }
    return {StatusCode::INTERNAL, "disk error"};
}

Status NodeServiceImpl::PutChunk(ServerContext* context,
                                 const storage::PutChunkRequest* request,
                                 storage::PutChunkResponse*)
{
    if(Status s = auth.check(*context); !s.ok()) return s;
    return toStatus(node.putChunk(request->chunk_id(), request->data(),
                                  request->sha256()));
}

Status NodeServiceImpl::GetChunk(ServerContext* context,
                                 const storage::ChunkRequest* request,
                                 storage::GetChunkResponse* response)
{
    if(Status s = auth.check(*context); !s.ok()) return s;
    return toStatus(node.getChunk(request->chunk_id(), *response->mutable_data()));
}

Status NodeServiceImpl::DeleteChunk(ServerContext* context,
                                    const storage::ChunkRequest* request,
                                    storage::DeleteChunkResponse* response)
{
    if(Status s = auth.check(*context); !s.ok()) return s;
    const auto result = node.deleteChunk(request->chunk_id());
    response->set_existed(result == StorageNode::Result::Ok);
    return result == StorageNode::Result::NotFound ? Status::OK : toStatus(result);
}

Status NodeServiceImpl::VerifyChunk(ServerContext* context,
                                    const storage::ChunkRequest* request,
                                    storage::VerifyChunkResponse* response)
{
    if(Status s = auth.check(*context); !s.ok()) return s;
    string sha256;
    int64_t size = 0;
    const auto result = node.checksumChunk(request->chunk_id(), sha256, size);
    response->set_sha256(sha256);
    response->set_size(size);
    return toStatus(result);
}

Status NodeServiceImpl::ListChunks(
    ServerContext* context, const storage::ListChunksRequest*,
    grpc::ServerWriter<storage::ListChunksResponse>* writer)
{
    if(Status s = auth.check(*context); !s.ok()) return s;
    try
    {
        storage::ListChunksResponse batch;
        node.listChunks([&](const string& id, int64_t size, int64_t age) {
            auto* entry = batch.add_chunks();
            entry->set_chunk_id(id);
            entry->set_size(size);
            entry->set_age_seconds(age);
            if(batch.chunks_size() == 1000)
            {
                writer->Write(batch);
                batch.Clear();
            }
        });
        if(batch.chunks_size() > 0) writer->Write(batch);
        return Status::OK;
    }
    catch(const exception& e)
    {
        // Never report a partial inventory as complete.
        return {StatusCode::INTERNAL, e.what()};
    }
}

Status NodeServiceImpl::Ping(ServerContext* context, const storage::PingRequest*,
                             storage::PingResponse* response)
{
    if(Status s = auth.check(*context); !s.ok()) return s;
    response->set_node_name(node.getName());
    response->set_instance_id(node.getInstanceId());
    return Status::OK;
}
