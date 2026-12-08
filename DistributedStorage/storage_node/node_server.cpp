#include "Config.h"
#include "ServerRunner.h"
#include "StorageNode.h"
#include "grpc/GrpcNodeClient.h"
#include "grpc/NodeServiceImpl.h"

#include <cstring>

using namespace std;

// One storage node process.
//   node_server                 serve
//   node_server --healthcheck   exit 0 if the local node answers a Ping
int main(int argc, char** argv)
{
    try
    {
        const string name = envString("NODE_NAME", "Node1");
        const string port = to_string(envInt("NODE_PORT", 50061, 1, 65535));
        const string token = envString("NODE_AUTH_TOKEN", "");

        if(argc > 1 && strcmp(argv[1], "--healthcheck") == 0)
        {
            NodeClientOptions options = NodeClientOptions::fromEnv();
            options.pingTimeout = chrono::seconds(2);
            string instance;
            return GrpcNodeClient(name, "localhost:" + port, options).ping(instance) ? 0 : 1;
        }

        const sigset_t signals = blockStopSignals();
        StorageNode node(name, envString("NODE_PATH", name));
        NodeServiceImpl service(node, token);
        if(token.empty()) logWarn("NODE_AUTH_TOKEN is not set: authentication is OFF");

        const string address = "0.0.0.0:" + port;
        grpc::ServerBuilder builder;
        builder.AddListeningPort(address, serverCredentials());
        builder.SetMaxReceiveMessageSize(64 << 20);
        builder.SetMaxSendMessageSize(64 << 20);
        builder.RegisterService(&service);
        logInfo("storage node " + name);
        serveUntilSignal(builder, address, signals);
        return 0;
    }
    catch(const exception& e)
    {
        logError(e.what());
        return 1;
    }
}
