#include "../grpc/StorageServiceImpl.h"

#include <iostream>
#include <vector>

using grpc::Status;

StorageServiceImpl::StorageServiceImpl()
{
}

Status StorageServiceImpl::UploadFile(
    ServerContext* context,
    const FileRequest* request,
    StatusResponse* response)
{
    string filename = request->filename();
    string content = request->content();

    // Replicate to all alive replica nodes
    vector<StorageNode*> replicas =
        coordinator.getReplicaNodes(filename);

    for(auto replica : replicas)
    {
        replica->uploadFile(filename, content);
    }

    // store checksum and metadata
    checksumManager.storeChecksum(filename, content);

    // build replica name list (simple alive list)
    vector<string> replicaNames;
    vector<string> nodeNames = {"Node1","Node2","Node3"};
    for(auto &n : nodeNames)
    {
        if(coordinator.isAlive(n))
            replicaNames.push_back(n);
    }

    coordinator.addFileMetadata(
        filename,
        content.size(),
        to_string(std::hash<string>{}(content)),
        replicaNames);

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

    string value;

    if(cache.get(filename, value))
    {
        cout << "Cache Hit" << endl;

        response->set_content(value);
        return Status::OK;
    }

    cout << "Cache Miss" << endl;

    StorageNode* node = coordinator.getNode(filename);

    if(node == nullptr)
    {
        response->set_content("");
        return Status::OK;
    }


    value = node->readFile(filename);

    if(checksumManager.verifyChecksum(filename, value))
    {
        cout << "Checksum Verified" << endl;

        cache.put(filename, value);

        response->set_content(value);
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

    StorageNode* node = coordinator.getNode(filename);

    if(node != nullptr)
    {
        node->deleteFile(filename);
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

    for(const string& node : metadata.replicas)
    {
        response->add_replicas(node);
    }

    return Status::OK;
}