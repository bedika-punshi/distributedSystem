#include "Config.h"
#include "Coordinator.h"
#include "ServerRunner.h"
#include "grpc/GrpcNodeClient.h"
#include "grpc/StorageServiceImpl.h"

#include <cstring>

using namespace std;

static int healthcheck(const string& port, const string& token)
{
    auto stub = storage::StorageService::NewStub(
        createAuthenticatedChannel("localhost:" + port, token));
    grpc::ClientContext context;
    context.set_deadline(chrono::system_clock::now() + chrono::seconds(2));
    storage::NodesStatusResponse response;
    return stub->GetNodesStatus(&context, {}, &response).ok() ? 0 : 1;
}

// The coordinator process.
//   grpc_server                 serve
//   grpc_server --healthcheck   exit 0 if the local coordinator answers
int main(int argc, char** argv)
{
    try
    {
        const string port = to_string(envInt("COORDINATOR_PORT", 50051, 1, 65535));
        const string token = envString("AUTH_TOKEN", "");
        if(argc > 1 && strcmp(argv[1], "--healthcheck") == 0)
        {
            return healthcheck(port, token);
        }

        const sigset_t signals = blockStopSignals();
        const NodeClientOptions options = NodeClientOptions::fromEnv();
        Coordinator coordinator(
            CoordinatorConfig::fromEnv(), [&](const string& name, const string& address) {
                return make_shared<GrpcNodeClient>(name, address, options);
            });
        StorageServiceImpl service(coordinator, token);
        if(token.empty()) logWarn("AUTH_TOKEN is not set: authentication is OFF");
        coordinator.start();

        const string address = "0.0.0.0:" + port;
        grpc::ServerBuilder builder;
        builder.AddListeningPort(address, serverCredentials());
        builder.RegisterService(&service);
        serveUntilSignal(builder, address, signals);
        coordinator.stop();
        return 0;
    }
    catch(const exception& e)
    {
        logError(e.what());
        return 1;
    }
}
