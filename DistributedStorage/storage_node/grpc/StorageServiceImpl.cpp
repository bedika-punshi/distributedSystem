#include "../grpc/StorageServiceImpl.h"

using grpc::Status;
using grpc::StatusCode;

Status StorageServiceImpl::UploadFile(
    ServerContext* context,
    const FileRequest* request,
    StatusResponse* response)
{
    response->set_success(true);

    response->set_message(
        "Upload RPC received");

    return Status::OK;
}

Status StorageServiceImpl::DownloadFile(
    ServerContext* context,
    const FileName* request,
    FileResponse* response)
{
    response->set_content(
        "Download RPC received");

    return Status::OK;
}

Status StorageServiceImpl::DeleteFile(
    ServerContext* context,
    const FileName* request,
    StatusResponse* response)
{
    response->set_success(true);

    response->set_message(
        "Delete RPC received");

    return Status::OK;
}