#include "StorageClient.h"

#include "../ChecksumManager.h"
#include "../Config.h"
#include "../Security.h"

using namespace std;
using grpc::ClientContext;
using grpc::Status;
using grpc::StatusCode;

StorageClient StorageClient::fromEnv()
{
    return StorageClient(createAuthenticatedChannel(
        envString("COORDINATOR_ADDRESS", "localhost:50051"), envString("AUTH_TOKEN", "")));
}

Status StorageClient::uploadFile(const string& name, const string& content)
{
    storage::FileRequest request;
    request.set_filename(name);
    request.set_content(content);
    storage::StatusResponse response;
    ClientContext context;
    return stub->UploadFile(&context, request, &response);
}

Status StorageClient::downloadFile(const string& name, string& content)
{
    storage::FileName request;
    request.set_filename(name);
    storage::FileResponse response;
    ClientContext context;
    const Status status = stub->DownloadFile(&context, request, &response);
    content = std::move(*response.mutable_content());
    return status;
}

Status StorageClient::uploadStream(const string& name, const Source& source)
{
    ClientContext context;
    storage::StatusResponse response;
    auto writer = stub->UploadFileStream(&context, &response);
    ChecksumManager::Stream hash;
    storage::UploadPart part;
    part.mutable_header()->set_filename(name);
    bool open = writer->Write(part);
    for(string piece; open && !(piece = source()).empty();)
    {
        hash.update(piece);
        part.set_data(std::move(piece));
        open = writer->Write(part);
    }
    if(open)
    {
        part.mutable_trailer()->set_sha256(hash.finish());
        writer->Write(part);
    }
    writer->WritesDone();
    return writer->Finish();
}

Status StorageClient::downloadStream(const string& name, const Sink& sink)
{
    storage::FileName request;
    request.set_filename(name);
    ClientContext context;
    auto reader = stub->DownloadFileStream(&context, request);
    ChecksumManager::Stream hash;
    storage::DownloadPart part;
    string expected;
    while(reader->Read(&part))
    {
        if(part.has_header())
        {
            expected = part.header().sha256();
            continue;
        }
        hash.update(part.data());
        sink(part.data());
    }
    const Status status = reader->Finish();
    if(status.ok() && hash.finish() != expected)
    {
        return {StatusCode::DATA_LOSS, "SHA-256 mismatch"};
    }
    return status;
}

Status StorageClient::deleteFile(const string& name)
{
    storage::FileName request;
    request.set_filename(name);
    storage::StatusResponse response;
    ClientContext context;
    return stub->DeleteFile(&context, request, &response);
}

Status StorageClient::getMetadata(const string& name, storage::MetadataResponse& out)
{
    storage::FileName request;
    request.set_filename(name);
    ClientContext context;
    return stub->GetMetadata(&context, request, &out);
}

Status StorageClient::getStats(storage::StatsResponse& out)
{
    ClientContext context;
    return stub->GetStats(&context, {}, &out);
}

Status StorageClient::getNodes(storage::NodesStatusResponse& out)
{
    ClientContext context;
    return stub->GetNodesStatus(&context, {}, &out);
}

Status StorageClient::recoverNode(const string& node, storage::StatusResponse& out)
{
    storage::NodeName request;
    request.set_node_name(node);
    ClientContext context;
    return stub->RecoverNode(&context, request, &out);
}

Status StorageClient::addNode(const string& node, const string& address)
{
    storage::NodeAddress request;
    request.set_node_name(node);
    request.set_address(address);
    storage::StatusResponse response;
    ClientContext context;
    return stub->AddNode(&context, request, &response);
}

Status StorageClient::removeNode(const string& node)
{
    storage::NodeName request;
    request.set_node_name(node);
    storage::StatusResponse response;
    ClientContext context;
    return stub->RemoveNode(&context, request, &response);
}

Status StorageClient::scrub(storage::RepairResponse& out)
{
    ClientContext context;
    return stub->RunScrub(&context, {}, &out);
}

Status StorageClient::resetCluster()
{
    storage::StatusResponse response;
    ClientContext context;
    return stub->ResetCluster(&context, {}, &response);
}
