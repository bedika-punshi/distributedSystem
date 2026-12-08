#ifndef STORAGE_CLIENT_H
#define STORAGE_CLIENT_H

#include "storage.grpc.pb.h"

#include <grpcpp/grpcpp.h>

#include <functional>
#include <memory>
#include <string>

// Thin client for the coordinator. Every call returns the gRPC status.
class StorageClient
{
public:
    explicit StorageClient(std::shared_ptr<grpc::Channel> channel)
        : stub(storage::StorageService::NewStub(channel)) {}

    // Address, token and TLS settings from COORDINATOR_ADDRESS, AUTH_TOKEN and
    // TLS_*.
    static StorageClient fromEnv();

    // Returns the next piece of the file; an empty string ends it.
    using Source = std::function<std::string()>;
    using Sink = std::function<void(const std::string& piece)>;

    grpc::Status uploadFile(const std::string& name, const std::string& content);
    grpc::Status downloadFile(const std::string& name, std::string& content);
    grpc::Status uploadStream(const std::string& name, const Source& source);
    // Verifies the SHA-256 of what it received; DATA_LOSS if it does not match.
    grpc::Status downloadStream(const std::string& name, const Sink& sink);

    grpc::Status deleteFile(const std::string& name);
    grpc::Status getMetadata(const std::string& name, storage::MetadataResponse& out);
    grpc::Status getStats(storage::StatsResponse& out);
    grpc::Status getNodes(storage::NodesStatusResponse& out);
    grpc::Status recoverNode(const std::string& node, storage::StatusResponse& out);
    grpc::Status addNode(const std::string& node, const std::string& address);
    grpc::Status removeNode(const std::string& node);
    grpc::Status scrub(storage::RepairResponse& out);
    grpc::Status resetCluster();

private:
    std::unique_ptr<storage::StorageService::Stub> stub;
};

#endif
