#include "../grpc/StorageServiceImpl.h"
#include "../StatsManager.h"

#include <iostream>
#include <unordered_set>
#include <vector>
#include <exception>

using grpc::Status;

StorageServiceImpl::StorageServiceImpl()
{
}

static const size_t CHUNK_SIZE = 4;

static string makeChunkId(
    const string& filename,
    int chunkIndex)
{
    return filename + ".chunk_" + to_string(chunkIndex);
}

Status StorageServiceImpl::UploadFile(
    ServerContext* context,
    const FileRequest* request,
    StatusResponse* response)
{
    string filename = request->filename();
    string content = request->content();

    long totalSize = content.size();
    int chunkCount = 0;

    if(totalSize > 0)
    {
        chunkCount = (totalSize + CHUNK_SIZE - 1) / CHUNK_SIZE;
    }

    vector<string> chunkIds;
    unordered_set<string> replicaSet;

    for(int chunkIndex = 0;
        chunkIndex < chunkCount;
        ++chunkIndex)
    {
        string chunkId = makeChunkId(filename, chunkIndex);
        chunkIds.push_back(chunkId);

        size_t start = chunkIndex * CHUNK_SIZE;
        size_t length = min(CHUNK_SIZE,
                            content.size() - start);

        string chunkContent =
            content.substr(start, length);

        vector<StorageNode*> replicas =
            coordinator.getReplicaNodes(chunkId);

        if(replicas.empty())
        {
            response->set_success(false);
            response->set_message("No alive replica nodes available");
            return Status::OK;
        }

        cout << "Chunk "
             << chunkIndex
             << " stored on ";

        for(auto replica : replicas)
        {
            replica->uploadFile(chunkId, chunkContent);
            cout << replica->getName() << " ";
            replicaSet.insert(replica->getName());
        }

        cout << endl;
    }

    checksumManager.storeChecksum(filename, content);

    vector<string> replicaNames(
        replicaSet.begin(),
        replicaSet.end());

    coordinator.addFileMetadata(
        filename,
        totalSize,
        to_string(std::hash<string>{}(content)),
        replicaNames,
        chunkIds,
        chunkCount);

    getStatsManager().incrementUploads();
    getStatsManager().incrementFilesStored();
    getStatsManager().incrementChunksStored(chunkCount);
    getStatsManager().addBytesStored(totalSize);

    response->set_success(true);
    response->set_message("Upload successful");

    return Status::OK;
}

Status StorageServiceImpl::DownloadFile(
    ServerContext* context,
    const FileName* request,
    FileResponse* response)
{
    string filename = request->filename();

    getStatsManager().incrementDownloads();

    string value;

    if(cache.get(filename, value))
    {
        cout << "Cache Hit" << endl;
        getStatsManager().incrementCacheHit();

        response->set_content(value);
        return Status::OK;
    }

    cout << "Cache Miss" << endl;
    getStatsManager().incrementCacheMiss();

    FileMetadata metadata;
    if(!coordinator.getFileMetadata(filename,
                                    metadata))
    {
        response->set_content("");
        return Status::OK;
    }

    string assembled;

    for(int chunkIndex = 0;
        chunkIndex < metadata.chunkCount;
        ++chunkIndex)
    {
        string chunkId = metadata.chunkIds[chunkIndex];

        cout << "Retrieving chunk "
             << chunkIndex
             << endl;

        vector<StorageNode*> replicas =
            coordinator.getReplicaNodes(chunkId);

        string chunkData;

        for(auto replica : replicas)
        {
            chunkData = replica->readFile(chunkId);

            if(!chunkData.empty())
            {
                break;
            }
        }

        if(chunkData.empty())
        {
            response->set_content("");
            return Status::OK;
        }

        assembled += chunkData;
    }

    cout << "Reassembling file" << endl;

    if(checksumManager.verifyChecksum(filename,
                                      assembled))
    {
        cout << "Checksum Verified" << endl;

        cache.put(filename, assembled);

        response->set_content(assembled);
    }
    else
    {
        cout << "File Corrupted" << endl;

        response->set_content("File Corrupted");
    }

    return Status::OK;
}

Status StorageServiceImpl::DeleteFile(
    ServerContext* context,
    const FileName* request,
    StatusResponse* response)
{
    string filename = request->filename();

    FileMetadata metadata;
    if(coordinator.getFileMetadata(filename,
                                   metadata))
    {
        for(const string& chunkId : metadata.chunkIds)
        {
            vector<StorageNode*> replicas =
                coordinator.getReplicaNodes(chunkId);

            for(auto replica : replicas)
            {
                replica->deleteFile(chunkId);
            }
        }

        coordinator.removeFileMetadata(filename);
        getStatsManager().incrementDeletes();
        getStatsManager().decrementFilesStored(1);
        getStatsManager().decrementChunksStored(metadata.chunkCount);
        getStatsManager().subtractBytesStored(metadata.size);

        response->set_success(true);
        response->set_message("Delete successful");
        return Status::OK;
    }

    StorageNode* node = coordinator.getNode(filename);

    if(node != nullptr)
    {
        node->deleteFile(filename);
        getStatsManager().incrementDeletes();
        response->set_success(true);
        response->set_message("Delete successful");
    }
    else
    {
        response->set_success(false);
        response->set_message("No live nodes available");
    }

    return Status::OK;
}

Status StorageServiceImpl::GetMetadata(
    ServerContext* context,
    const FileName* request,
    MetadataResponse* response)
{
    string filename = request->filename();

    FileMetadata metadata;

    if(!coordinator.getFileMetadata(
            filename,
            metadata))
    {
        response->set_success(false);
        response->set_message("Metadata not found");
        return Status::OK;
    }

    response->set_success(true);
    response->set_message("Metadata found");
    response->set_filename(metadata.filename);
    response->set_size(metadata.size);
    response->set_checksum(metadata.checksum);
    response->set_timestamp(metadata.timestamp);
    response->set_chunk_count(metadata.chunkCount);

    for(const string& node : metadata.replicas)
    {
        response->add_replicas(node);
    }

    for(const string& chunkId : metadata.chunkIds)
    {
        response->add_chunk_ids(chunkId);
    }

    return Status::OK;
}

Status StorageServiceImpl::GetStats(
    ServerContext* context,
    const Empty* request,
    StatsResponse* response)
{
    StatsManager& stats = getStatsManager();

    response->set_success(true);
    response->set_message("Statistics retrieved successfully");
    response->set_uploads(stats.getTotalUploads());
    response->set_downloads(stats.getTotalDownloads());
    response->set_deletes(stats.getTotalDeletes());
    response->set_cache_hits(stats.getCacheHits());
    response->set_cache_misses(stats.getCacheMisses());
    response->set_node_failures(stats.getNodeFailures());
    response->set_node_recoveries(stats.getNodeRecoveries());
    response->set_files_stored(stats.getFilesStored());
    response->set_chunks_stored(stats.getChunksStored());
    response->set_total_bytes_stored(stats.getTotalBytesStored());

    return Status::OK;
}

Status StorageServiceImpl::RecoverNode(
    ServerContext* context,
    const NodeName* request,
    StatusResponse* response)
{
    string nodeName = request->node_name();

    try
    {
        coordinator.recoverNode(nodeName);
        getStatsManager().incrementNodeRecoveries();

        response->set_success(true);
        response->set_message("Recovery completed successfully for " + nodeName);

        return Status::OK;
    }
    catch(const exception& e)
    {
        response->set_success(false);
        response->set_message("Recovery failed: " + string(e.what()));

        return Status(grpc::StatusCode::INTERNAL,
                      "Recovery failed");
    }
}

Status StorageServiceImpl::GetNodesStatus(
    ServerContext* context,
    const Empty* request,
    NodesStatusResponse* response)
{
    response->set_success(true);
    response->set_message("Node statuses retrieved successfully");
    response->set_node1_alive(coordinator.isAlive("Node1"));
    response->set_node2_alive(coordinator.isAlive("Node2"));
    response->set_node3_alive(coordinator.isAlive("Node3"));

    return Status::OK;
}

Status StorageServiceImpl::ResetCluster(
    ServerContext* context,
    const Empty* request,
    StatusResponse* response)
{
    try
    {
        coordinator.resetCluster();
        cache.clear();

        response->set_success(true);
        response->set_message("Cluster reset successfully");

        return Status::OK;
    }
    catch(const exception& e)
    {
        response->set_success(false);
        response->set_message("Cluster reset failed: " + string(e.what()));

        return Status(grpc::StatusCode::INTERNAL,
                      "Cluster reset failed");
    }
}