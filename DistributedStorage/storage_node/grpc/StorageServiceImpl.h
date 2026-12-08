#ifndef STORAGE_SERVICE_IMPL_H
#define STORAGE_SERVICE_IMPL_H

#include "../Coordinator.h"
#include "../Security.h"
#include "storage.grpc.pb.h"

#include <functional>

// Client-facing gRPC API: authentication, message conversion, error mapping.
class StorageServiceImpl final : public storage::StorageService::Service
{
public:
    StorageServiceImpl(Coordinator& coordinator, std::string token)
        : coordinator(coordinator), auth(std::move(token)) {}

    template <typename T> using Reader = grpc::ServerReader<T>;
    template <typename T> using Writer = grpc::ServerWriter<T>;
    using Context = grpc::ServerContext;
    using Status = grpc::Status;

    // Unary transfers must fit into one default-sized gRPC message (4 MiB).
    static constexpr int64_t kMaxUnaryBytes = (4 << 20) - (16 << 10);

    Status UploadFile(Context*, const storage::FileRequest*, storage::StatusResponse*) override;
    Status DownloadFile(Context*, const storage::FileName*, storage::FileResponse*) override;
    Status UploadFileStream(Context*, Reader<storage::UploadPart>*, storage::StatusResponse*) override;
    Status DownloadFileStream(Context*, const storage::FileName*, Writer<storage::DownloadPart>*) override;
    Status DeleteFile(Context*, const storage::FileName*, storage::StatusResponse*) override;
    Status GetMetadata(Context*, const storage::FileName*, storage::MetadataResponse*) override;
    Status GetStats(Context*, const storage::Empty*, storage::StatsResponse*) override;
    Status GetNodesStatus(Context*, const storage::Empty*, storage::NodesStatusResponse*) override;
    Status RecoverNode(Context*, const storage::NodeName*, storage::StatusResponse*) override;
    Status ResetCluster(Context*, const storage::Empty*, storage::StatusResponse*) override;
    Status AddNode(Context*, const storage::NodeAddress*, storage::StatusResponse*) override;
    Status RemoveNode(Context*, const storage::NodeName*, storage::StatusResponse*) override;
    Status RunScrub(Context*, const storage::Empty*, storage::RepairResponse*) override;

private:
    Coordinator& coordinator;
    const TokenAuth auth;

    // Checks the token, runs the handler, turns exceptions into a status.
    Status handle(const Context* context, const std::function<void()>& body) const;
};

#endif
