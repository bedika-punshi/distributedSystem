#include "grpc_client/StorageClient.h"

#include <fstream>
#include <iostream>
#include <sstream>

using namespace std;

static const char* kHelp =
    "PUT <name> <text>          store text\n"
    "GET <name>                 print a file\n"
    "PUTFILE <name> <path>      stream a local file of any size to the cluster\n"
    "GETFILE <name> <path>      stream a file from the cluster to a local path\n"
    "DELETE <name>\n"
    "META <name>                chunks, checksums and replica locations\n"
    "NODES                      heartbeat state of every node\n"
    "STATS\n"
    "RECOVER <node>\n"
    "ADDNODE <node> <host:port>\n"
    "REMOVENODE <node>\n"
    "SCRUB\n"
    "EXIT\n";

static void report(const grpc::Status& status, const string& success = "OK")
{
    if(status.ok()) cout << success << endl;
    else cout << "Error: " << status.error_message() << endl;
}

static bool run(StorageClient& client, const string& line)
{
    stringstream input(line);
    string operation, name, rest;
    input >> operation >> name;
    getline(input >> ws, rest);

    if(operation == "PUT") report(client.uploadFile(name, rest));
    else if(operation == "GET")
    {
        string content;
        const auto status = client.downloadFile(name, content);
        report(status, content);
    }
    else if(operation == "PUTFILE")
    {
        ifstream file(rest, ios::binary);
        if(!file)
        {
            cout << "Error: cannot read " << rest << endl;
            return true;
        }
        report(client.uploadStream(name, [&] {
            string piece(1 << 20, '\0');
            file.read(piece.data(), static_cast<streamsize>(piece.size()));
            piece.resize(static_cast<size_t>(file.gcount()));
            return piece;
        }));
    }
    else if(operation == "GETFILE")
    {
        ofstream file(rest, ios::binary);
        const auto status = client.downloadStream(
            name, [&](const string& piece) { file.write(piece.data(), static_cast<streamsize>(piece.size())); });
        file.close();
        if(status.ok() && !file) cout << "Error: cannot write " << rest << endl;
        else report(status);
    }
    else if(operation == "DELETE") report(client.deleteFile(name));
    else if(operation == "META")
    {
        storage::MetadataResponse response;
        report(client.getMetadata(name, response), response.DebugString());
    }
    else if(operation == "NODES")
    {
        storage::NodesStatusResponse response;
        const auto status = client.getNodes(response);
        if(!status.ok()) report(status);
        for(const auto& node : response.nodes())
        {
            cout << node.name() << ' ' << node.address() << ' ' << node.state()
                 << (node.recovering() ? " recovering" : "")
                 << (node.draining() ? " draining" : "") << ' ' << node.chunks()
                 << " chunks" << endl;
        }
    }
    else if(operation == "STATS")
    {
        storage::StatsResponse response;
        report(client.getStats(response), response.DebugString());
    }
    else if(operation == "RECOVER")
    {
        storage::StatusResponse response;
        const auto status = client.recoverNode(name, response);
        report(status, response.message());
    }
    else if(operation == "ADDNODE") report(client.addNode(name, rest));
    else if(operation == "REMOVENODE") report(client.removeNode(name));
    else if(operation == "SCRUB")
    {
        storage::RepairResponse response;
        report(client.scrub(response), response.DebugString());
    }
    else if(operation == "EXIT") return false;
    else if(!operation.empty()) cout << kHelp;
    return true;
}

int main()
{
    try
    {
        StorageClient client = StorageClient::fromEnv();
        cout << kHelp;
        for(string line; cout << "> " << flush, getline(cin, line);)
        {
            if(!run(client, line)) break;
        }
        return 0;
    }
    catch(const exception& e)
    {
        cerr << e.what() << endl;
        return 1;
    }
}
