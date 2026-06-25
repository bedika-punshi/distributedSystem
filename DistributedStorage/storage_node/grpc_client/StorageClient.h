#ifndef STORAGE_CLIENT_H
#define STORAGE_CLIENT_H

#include <memory>
#include <grpcpp/grpcpp.h>

#include "../grpc/storage.grpc.pb.h"

using grpc::Channel;
using grpc::ClientContext;
using grpc::Status;

using storage::StorageService;
using storage::FileRequest;
using storage::FileName;
using storage::FileResponse;
using storage::StatusResponse;
using storage::MetadataResponse;
using storage::NodeName;
using storage::Empty;
using storage::StatsResponse;

class StorageClient
{
private:

    std::unique_ptr<StorageService::Stub> stub_;

public:

    StorageClient(
        std::shared_ptr<Channel> channel);

    void uploadFile(
        std::string filename,
        std::string content);

    void downloadFile(
        std::string filename);

    void deleteFile(
        std::string filename);

    void getMetadata(
        std::string filename);

    void recoverNode(
        std::string nodeName);

    void getStats();
};

#endif