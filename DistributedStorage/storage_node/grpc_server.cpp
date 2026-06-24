#include <iostream>

#include <grpcpp/grpcpp.h>

#include "grpc/StorageServiceImpl.h"

using grpc::Server;
using grpc::ServerBuilder;

using namespace std;

void RunServer()
{
    string serverAddress =
        "0.0.0.0:50051";

    StorageServiceImpl service;

    ServerBuilder builder;

    builder.AddListeningPort(
        serverAddress,
        grpc::InsecureServerCredentials());

    builder.RegisterService(
        &service);

    unique_ptr<Server> server(
        builder.BuildAndStart());

    cout << "gRPC Server listening on "
         << serverAddress
         << endl;

    server->Wait();
}

int main()
{
    RunServer();

    return 0;
}