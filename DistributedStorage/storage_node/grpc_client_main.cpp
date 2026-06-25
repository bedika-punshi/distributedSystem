#include <iostream>
#include <sstream>

#include <grpcpp/grpcpp.h>

#include "grpc_client/StorageClient.h"

using namespace std;

int main()
{
    StorageClient client(
        grpc::CreateChannel(
            "localhost:50051",
            grpc::InsecureChannelCredentials()));

    cout << "Connected to gRPC server successfully"
         << endl;

    while(true)
    {
        cout << "\nEnter command:\n";

        string input;

        getline(cin,input);

        stringstream ss(input);

        string operation;
        string filename;
        string content;

        ss >> operation;
        ss >> filename;

        getline(ss,content);

        if(content.size() > 0)
        {
            content.erase(0,1);
        }

        if(operation == "PUT")
        {
            client.uploadFile(
                filename,
                content);
        }
        else if(operation == "GET")
        {
            client.downloadFile(
                filename);
        }
        else if(operation == "DELETE")
        {
            client.deleteFile(
                filename);
        }
        else if(operation == "META")
        {
            client.getMetadata(
                filename);
        }
        else if(operation == "RECOVER")
        {
            client.recoverNode(
                filename);
        }
        else if(operation == "STATS")
        {
            client.getStats();
        }
        else if(operation == "EXIT")
        {
            break;
        }
        else
        {
            cout << "Unknown command"
                 << endl;
        }
    }

    return 0;
}