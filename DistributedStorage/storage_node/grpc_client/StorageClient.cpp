#include "../grpc_client/StorageClient.h"

#include <iostream>

using namespace std;

StorageClient::StorageClient(
    shared_ptr<Channel> channel)
{
    stub_ =
        StorageService::NewStub(channel);
}

void StorageClient::uploadFile(
    string filename,
    string content)
{
    FileRequest request;

    request.set_filename(filename);
    request.set_content(content);

    StatusResponse response;

    ClientContext context;

    Status status =
        stub_->UploadFile(
            &context,
            request,
            &response);

    if(status.ok())
    {
        cout << response.message()
             << endl;
    }
}

void StorageClient::getMetadata(
    string filename)
{
    FileName request;
    request.set_filename(filename);

    MetadataResponse response;
    ClientContext context;

    Status status =
        stub_->GetMetadata(
            &context,
            request,
            &response);

    if(status.ok())
    {
        if(response.success())
        {
            cout << "----- METADATA -----" << endl;
            cout << "Filename: " << response.filename() << endl;
            cout << "Size: " << response.size() << " bytes" << endl;
            cout << "Checksum: " << response.checksum() << endl;
            cout << "Timestamp: " << response.timestamp() << endl;
            cout << "Chunk count: " << response.chunk_count() << endl;
            cout << "Chunk IDs: ";
            for(const auto& chunkId : response.chunk_ids())
            {
                cout << chunkId << " ";
            }
            cout << endl;
            cout << "Replicas: ";
            for(const auto& replica : response.replicas())
            {
                cout << replica << " ";
            }
            cout << endl;
        }
        else
        {
            cout << response.message() << endl;
        }
    }
}

void StorageClient::downloadFile(
    string filename)
{
    FileName request;

    request.set_filename(filename);

    FileResponse response;

    ClientContext context;

    Status status =
        stub_->DownloadFile(
            &context,
            request,
            &response);

    if(status.ok())
    {
        cout << response.content()
             << endl;
    }
}

void StorageClient::deleteFile(
    string filename)
{
    FileName request;

    request.set_filename(filename);

    StatusResponse response;

    ClientContext context;

    Status status =
        stub_->DeleteFile(
            &context,
            request,
            &response);

    if(status.ok())
    {
        cout << response.message()
             << endl;
    }
}

void StorageClient::recoverNode(
    string nodeName)
{
    NodeName request;

    request.set_node_name(nodeName);

    StatusResponse response;

    ClientContext context;

    Status status =
        stub_->RecoverNode(
            &context,
            request,
            &response);

    if(status.ok())
    {
        cout << response.message()
             << endl;
    }
    else
    {
        cout << "Recovery failed: "
             << status.error_message()
             << endl;
    }
}