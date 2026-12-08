#ifndef STORAGE_SERVICE_IMPL_H
#define STORAGE_SERVICE_IMPL_H

#include <grpcpp/grpcpp.h>

#include "../grpc/storage.grpc.pb.h"

#include "../Coordinator.h"
#include "../LRUCache.h"
#include "../ChecksumManager.h"

using grpc::ServerContext;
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
using storage::NodesStatusResponse;

class StorageServiceImpl final :
    public StorageService::Service
{
public:

    StorageServiceImpl();

    Status UploadFile(ServerContext* context,
                      const FileRequest* request,
                      StatusResponse* response) override;

    Status DownloadFile(ServerContext* context,
                        const FileName* request,
                        FileResponse* response) override;

    Status DeleteFile(ServerContext* context,
                      const FileName* request,
                      StatusResponse* response) override;

    Status GetMetadata(ServerContext* context,
                       const FileName* request,
                       MetadataResponse* response) override;

    Status RecoverNode(ServerContext* context,
                       const NodeName* request,
                       StatusResponse* response) override;

    Status GetStats(ServerContext* context,
                    const Empty* request,
                    StatsResponse* response) override;

    Status GetNodesStatus(ServerContext* context,
                          const Empty* request,
                          NodesStatusResponse* response) override;

    Status ResetCluster(ServerContext* context,
                        const Empty* request,
                        StatusResponse* response) override;

private:
    Coordinator coordinator;
    LRUCache cache{5};
    ChecksumManager checksumManager;
};

#endif