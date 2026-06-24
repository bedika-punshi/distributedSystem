#ifndef STORAGE_SERVICE_IMPL_H
#define STORAGE_SERVICE_IMPL_H

#include <grpcpp/grpcpp.h>

#include "../grpc/storage.grpc.pb.h"

using grpc::ServerContext;
using grpc::Status;

using storage::StorageService;
using storage::FileRequest;
using storage::FileName;
using storage::FileResponse;
using storage::StatusResponse;

class StorageServiceImpl final :
    public StorageService::Service
{
public:

    Status UploadFile(ServerContext* context,
                      const FileRequest* request,
                      StatusResponse* response) override;

    Status DownloadFile(ServerContext* context,
                        const FileName* request,
                        FileResponse* response) override;

    Status DeleteFile(ServerContext* context,
                      const FileName* request,
                      StatusResponse* response) override;
};

#endif