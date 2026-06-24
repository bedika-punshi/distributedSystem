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