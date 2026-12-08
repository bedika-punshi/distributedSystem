#include "StorageServiceImpl.h"

#include "../Log.h"

#include <algorithm>
#include <set>

using namespace std;
using grpc::StatusCode;
using Status = grpc::Status;
using Context = grpc::ServerContext;

namespace
{
StatusCode toGrpc(BlobError::Code code)
{
    switch(code)
    {
    case BlobError::Code::InvalidArgument: return StatusCode::INVALID_ARGUMENT;
    case BlobError::Code::NotFound:        return StatusCode::NOT_FOUND;
    case BlobError::Code::TooLarge:        return StatusCode::RESOURCE_EXHAUSTED;
    case BlobError::Code::Unavailable:     return StatusCode::UNAVAILABLE;
    case BlobError::Code::DataLoss:        return StatusCode::DATA_LOSS;
    case BlobError::Code::Conflict:        return StatusCode::FAILED_PRECONDITION;
    }
    return StatusCode::INTERNAL;
}

void succeed(storage::StatusResponse* response, const string& message)
{
    response->set_success(true);
    response->set_message(message);
}
}

Status StorageServiceImpl::handle(const Context* context, const function<void()>& body) const
{
    if(Status s = auth.check(*context); !s.ok()) return s;
    try
    {
        body();
        return Status::OK;
    }
    catch(const BlobError& e)
    {
        return {toGrpc(e.code), e.what()};
    }
    catch(const exception& e)
    {
        logError(string("request failed: ") + e.what());
        return {StatusCode::INTERNAL, "internal error"};
    }
}

Status StorageServiceImpl::UploadFile(Context* context, const storage::FileRequest* request,
                                      storage::StatusResponse* response)
{
    return handle(context, [&] {
        auto upload = coordinator.beginUpload(request->filename());
        upload->append(request->content());
        upload->commit();
        succeed(response, "Upload successful");
    });
}

Status StorageServiceImpl::UploadFileStream(Context* context, Reader<storage::UploadPart>* reader,
                                            storage::StatusResponse* response)
{
    return handle(context, [&] {
        const auto invalid = [](const char* why) {
            return BlobError(BlobError::Code::InvalidArgument, why);
        };
        storage::UploadPart part;
        if(!reader->Read(&part) || !part.has_header())
        {
            throw invalid("the first message must be the header");
        }
        auto upload = coordinator.beginUpload(part.header().filename());
        while(reader->Read(&part))
        {
            if(part.part_case() == storage::UploadPart::kData)
            {
                upload->append(part.data());
                continue;
            }
            if(!part.has_trailer() || part.trailer().sha256().empty())
            {
                throw invalid("expected data or a trailer with a SHA-256");
            }
            upload->commit(part.trailer().sha256());
            succeed(response, "Upload successful");
            return;
        }
        throw invalid("the stream ended without a trailer");
    });
}

Status StorageServiceImpl::DownloadFile(Context* context, const storage::FileName* request,
                                        storage::FileResponse* response)
{
    return handle(context, [&] {
        auto download = coordinator.openDownload(request->filename());
        const FileMetadata& file = download->metadata();
        if(file.size > kMaxUnaryBytes)
        {
            throw BlobError(BlobError::Code::TooLarge,
                            "file is too large for DownloadFile, use DownloadFileStream");
        }
        string* content = response->mutable_content();
        content->reserve(static_cast<size_t>(file.size));
        for(size_t i = 0; i < file.chunks.size(); ++i) content->append(*download->readChunk(i));
    });
}

Status StorageServiceImpl::DownloadFileStream(Context* context, const storage::FileName* request,
                                              Writer<storage::DownloadPart>* writer)
{
    return handle(context, [&] {
        auto download = coordinator.openDownload(request->filename());
        const FileMetadata& file = download->metadata();
        storage::DownloadPart part;
        part.mutable_header()->set_filename(file.filename);
        part.mutable_header()->set_size(file.size);
        part.mutable_header()->set_sha256(file.checksum);
        writer->Write(part);

        const size_t piece = 1 << 20;
        for(size_t i = 0; i < file.chunks.size(); ++i)
        {
            const LRUCache::Value chunk = download->readChunk(i);
            for(size_t offset = 0; offset < chunk->size(); offset += piece)
            {
                part.set_data(chunk->data() + offset, min(piece, chunk->size() - offset));
                if(!writer->Write(part)) return; // the client is gone
            }
        }
    });
}

Status StorageServiceImpl::DeleteFile(Context* context, const storage::FileName* request,
                                      storage::StatusResponse* response)
{
    return handle(context, [&] {
        coordinator.deleteFile(request->filename());
        succeed(response, "Delete successful");
    });
}

Status StorageServiceImpl::GetMetadata(Context* context, const storage::FileName* request,
                                       storage::MetadataResponse* response)
{
    return handle(context, [&] {
        const auto file = coordinator.metadata().getMetadata(request->filename());
        if(!file)
        {
            response->set_success(false);
            response->set_message("Metadata not found");
            return;
        }
        response->set_success(true);
        response->set_message("Metadata found");
        response->set_filename(file->filename);
        response->set_size(file->size);
        response->set_checksum(file->checksum);
        response->set_timestamp(file->timestamp);
        response->set_chunk_count(static_cast<int>(file->chunks.size()));
        set<string> replicas;
        for(const auto& chunk : file->chunks)
        {
            response->add_chunk_ids(chunk.id);
            auto* out = response->add_chunks();
            out->set_chunk_id(chunk.id);
            out->set_size(chunk.size);
            out->set_sha256(chunk.sha256);
            for(const auto& node : chunk.nodes) out->add_nodes(node);
            replicas.insert(chunk.nodes.begin(), chunk.nodes.end());
        }
        for(const auto& node : replicas) response->add_replicas(node);
    });
}

Status StorageServiceImpl::GetStats(Context* context, const storage::Empty*,
                                    storage::StatsResponse* response)
{
    return handle(context, [&] {
        const StatsManager& stats = coordinator.stats();
        const auto totals = coordinator.metadata().totals();
        response->set_success(true);
        response->set_message("Statistics retrieved successfully");
        response->set_uploads(stats.uploads);
        response->set_downloads(stats.downloads);
        response->set_deletes(stats.deletes);
        response->set_cache_hits(stats.cacheHits);
        response->set_cache_misses(stats.cacheMisses);
        response->set_cache_hit_rate(stats.cacheHitRate());
        response->set_cache_bytes(static_cast<int64_t>(coordinator.chunkCache().bytes()));
        response->set_cache_capacity_bytes(
            static_cast<int64_t>(coordinator.chunkCache().capacity()));
        response->set_node_failures(stats.nodeFailures);
        response->set_node_recoveries(stats.nodeRecoveries);
        response->set_files_stored(totals.files);
        response->set_chunks_stored(totals.chunks);
        response->set_total_bytes_stored(totals.bytes);
        response->set_chunks_recovered(stats.chunksRecovered);
        response->set_chunks_rebalanced(stats.chunksRebalanced);
        response->set_corruptions_detected(stats.corruptionsDetected);
        response->set_corruptions_repaired(stats.corruptionsRepaired);
        response->set_orphans_removed(stats.orphansRemoved);
        response->set_replica_fallbacks(stats.replicaFallbacks);
        response->set_scrub_runs(stats.scrubRuns);
        response->set_pending_deletes(
            static_cast<int64_t>(coordinator.metadata().tombstoneCount()));
    });
}

Status StorageServiceImpl::GetNodesStatus(Context* context, const storage::Empty*,
                                          storage::NodesStatusResponse* response)
{
    return handle(context, [&] {
        response->set_success(true);
        response->set_message("Node statuses retrieved successfully");
        response->set_node1_alive(coordinator.isAlive("Node1"));
        response->set_node2_alive(coordinator.isAlive("Node2"));
        response->set_node3_alive(coordinator.isAlive("Node3"));
        for(const auto& node : coordinator.nodesStatus())
        {
            auto* out = response->add_nodes();
            out->set_name(node.record.name);
            out->set_address(node.record.address);
            out->set_state(toString(node.heartbeat.state));
            out->set_missed_heartbeats(node.heartbeat.misses);
            out->set_last_seen_ms_ago(
                node.heartbeat.instanceId.empty()
                    ? -1
                    : chrono::duration_cast<chrono::milliseconds>(
                          chrono::steady_clock::now() - node.heartbeat.lastSeen).count());
            out->set_recovering(node.recovering);
            out->set_draining(node.record.draining);
            out->set_chunks(node.chunks);
            out->set_last_recovery_ms(node.lastRecoveryMs);
            out->set_last_recovery_chunks(node.lastRecoveryChunks);
        }
    });
}

Status StorageServiceImpl::RecoverNode(Context* context, const storage::NodeName* request,
                                       storage::StatusResponse* response)
{
    return handle(context, [&] {
        const string& name = request->node_name();
        const auto report = coordinator.recoverNode(name);
        response->set_success(report.complete);
        response->set_message(
            (report.complete ? "Recovery completed successfully for "
                             : "Recovery is incomplete and will be retried for ") +
            name + ": " + to_string(report.chunksCopied) + " chunks restored, " +
            to_string(report.orphansRemoved) + " orphans removed");
    });
}

Status StorageServiceImpl::ResetCluster(Context* context, const storage::Empty*,
                                        storage::StatusResponse* response)
{
    return handle(context, [&] {
        coordinator.resetCluster();
        succeed(response, "Cluster reset successfully");
    });
}

Status StorageServiceImpl::AddNode(Context* context, const storage::NodeAddress* request,
                                   storage::StatusResponse* response)
{
    return handle(context, [&] {
        coordinator.addNode(request->node_name(), request->address());
        succeed(response, request->node_name() + " added, rebalancing in the background");
    });
}

Status StorageServiceImpl::RemoveNode(Context* context, const storage::NodeName* request,
                                      storage::StatusResponse* response)
{
    return handle(context, [&] {
        coordinator.removeNode(request->node_name());
        succeed(response, request->node_name() + " is draining");
    });
}

Status StorageServiceImpl::RunScrub(Context* context, const storage::Empty*,
                                    storage::RepairResponse* response)
{
    return handle(context, [&] {
        const auto report = coordinator.scrub();
        response->set_success(report.complete);
        response->set_message(report.complete ? "Scrub complete"
                                              : "Scrub incomplete: some nodes or chunks "
                                                "could not be checked or repaired");
        response->set_chunks_checked(report.chunksChecked);
        response->set_chunks_copied(report.chunksCopied);
        response->set_corrupt_found(report.corruptFound);
        response->set_corrupt_repaired(report.corruptRepaired);
        response->set_orphans_removed(report.orphansRemoved);
        response->set_duration_ms(report.durationMs);
    });
}
