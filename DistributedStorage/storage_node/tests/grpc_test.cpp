// Real gRPC servers on localhost: node services, coordinator and client.
#include "Security.h"
#include "grpc/GrpcNodeClient.h"
#include "grpc/NodeServiceImpl.h"
#include "grpc/StorageServiceImpl.h"
#include "grpc_client/StorageClient.h"
#include "test_cluster.h"

#include <google/protobuf/descriptor.h>
#include <grpcpp/generic/generic_stub.h>

using namespace std;
using grpc::StatusCode;

namespace
{
// A node "process": server + service + disk, restartable on the same port.
struct NodeProcess
{
    string name, dir, token;
    int port = 0;
    unique_ptr<StorageNode> node;
    unique_ptr<NodeServiceImpl> service;
    unique_ptr<grpc::Server> server;

    void start()
    {
        node = make_unique<StorageNode>(name, dir);
        service = make_unique<NodeServiceImpl>(*node, token);
        grpc::ServerBuilder builder;
        builder.AddChannelArgument(GRPC_ARG_ALLOW_REUSEPORT, 0);
        builder.SetMaxReceiveMessageSize(64 << 20);
        builder.AddListeningPort("localhost:" + to_string(port), serverCredentials(), &port);
        builder.RegisterService(service.get());
        server = builder.BuildAndStart();
        ASSERT_TRUE(server);
    }
    void kill()
    {
        server->Shutdown(chrono::system_clock::now());
        server->Wait();
        server.reset();
    }
    ~NodeProcess() { if(server) kill(); }
};
}

struct GrpcTest : testing::Test
{
    const string token = "client-secret";
    const string nodeToken = "node-secret";
    TempDir dir;
    vector<unique_ptr<NodeProcess>> nodes;
    unique_ptr<Coordinator> coordinator;
    unique_ptr<StorageServiceImpl> service;
    unique_ptr<grpc::Server> server;
    int port = 0;

    string address() const { return "localhost:" + to_string(port); }

    void startCluster()
    {
        CoordinatorConfig config;
        config.metadataPath = dir.path + "/m.db";
        config.chunkSize = 1 << 20;
        config.maxFileSize = 40 << 20;
        config.cacheBytes = 0;
        config.heartbeatInterval = chrono::milliseconds(100);
        // Too long to help: recovery must succeed at the first attempt.
        config.maintenanceInterval = chrono::minutes(10);
        config.scrubInterval = chrono::milliseconds(0);
        for(int i = 1; i <= 3; ++i)
        {
            auto node = make_unique<NodeProcess>();
            node->name = "Node" + to_string(i);
            node->dir = dir.path + "/" + node->name;
            node->token = nodeToken;
            node->start();
            config.nodes.emplace_back(node->name, "localhost:" + to_string(node->port));
            nodes.push_back(std::move(node));
        }
        NodeClientOptions options;
        options.token = nodeToken;
        coordinator = make_unique<Coordinator>(config, [=](const string& n, const string& a) {
            return make_shared<GrpcNodeClient>(n, a, options);
        });
        coordinator->start();
        service = make_unique<StorageServiceImpl>(*coordinator, token);
        grpc::ServerBuilder builder;
        builder.AddListeningPort("localhost:0", serverCredentials(), &port);
        builder.RegisterService(service.get());
        server = builder.BuildAndStart();
        ASSERT_TRUE(server);
    }
    void TearDown() override
    {
        if(server)
        {
            server->Shutdown(chrono::system_clock::now());
            server->Wait();
        }
        coordinator.reset();
        for(const char* v : {"TLS_ENABLED", "TLS_CERT_FILE", "TLS_KEY_FILE", "TLS_CA_FILE"}) unsetenv(v);
    }
    StorageClient client(const string& t) { return StorageClient(createAuthenticatedChannel(address(), t)); }

    static grpc::Status upload(StorageClient& client, const string& name, const string& data)
    {
        size_t offset = 0;
        return client.uploadStream(name, [&] {
            string piece = data.substr(offset, 300000);
            offset += piece.size();
            return piece;
        });
    }
    static string download(StorageClient& client, const string& name)
    {
        string data;
        const auto status = client.downloadStream(name, [&](const string& p) { data += p; });
        EXPECT_TRUE(status.ok()) << status.error_message();
        return data;
    }
};

TEST_F(GrpcTest, StreamingAndUnaryTransfers)
{
    startCluster();
    StorageClient c = client(token);
    const string big = CoordinatorTest::text((20 << 20) + 12345); // above the message limit
    ASSERT_TRUE(upload(c, "big", big).ok());
    EXPECT_EQ(download(c, "big"), big);
    string out;
    EXPECT_EQ(c.downloadFile("big", out).error_code(), StatusCode::RESOURCE_EXHAUSTED);

    const string binary("\x00\xff\xfe binary \x80", 13);
    ASSERT_TRUE(c.uploadFile("small", binary).ok());
    ASSERT_TRUE(c.downloadFile("small", out).ok());
    EXPECT_EQ(out, binary);
    EXPECT_EQ(download(c, "small"), binary);

    ASSERT_TRUE(c.uploadFile("empty", "").ok());
    EXPECT_EQ(download(c, "empty"), "");

    EXPECT_EQ(upload(c, "huge", string(41 << 20, 'x')).error_code(), StatusCode::RESOURCE_EXHAUSTED);
    EXPECT_EQ(c.uploadFile("../x", "x").error_code(), StatusCode::INVALID_ARGUMENT);
    EXPECT_EQ(upload(c, "a/b", "x").error_code(), StatusCode::INVALID_ARGUMENT);
    EXPECT_EQ(c.downloadFile("missing", out).error_code(), StatusCode::NOT_FOUND);
    ASSERT_TRUE(c.deleteFile("small").ok());
    EXPECT_EQ(c.deleteFile("small").error_code(), StatusCode::NOT_FOUND);
}

TEST_F(GrpcTest, StreamWithoutTrailerStoresNothing)
{
    startCluster();
    auto stub = storage::StorageService::NewStub(createAuthenticatedChannel(address(), token));
    grpc::ClientContext context;
    storage::StatusResponse response;
    auto writer = stub->UploadFileStream(&context, &response);
    storage::UploadPart part;
    part.mutable_header()->set_filename("truncated");
    writer->Write(part);
    part.set_data(string(3 << 20, 'x'));
    writer->Write(part);
    writer->WritesDone();
    EXPECT_EQ(writer->Finish().error_code(), StatusCode::INVALID_ARGUMENT);
    EXPECT_FALSE(coordinator->metadata().getMetadata("truncated"));
}

TEST_F(GrpcTest, NodeCrashFailoverAndAutomaticRecovery)
{
    startCluster();
    StorageClient c = client(token);
    const string before = CoordinatorTest::text(5 << 20, 1);
    const string during = CoordinatorTest::text(5 << 20, 2);
    ASSERT_TRUE(upload(c, "before", before).ok());

    nodes[1]->kill();
    EXPECT_EQ(download(c, "before"), before);
    ASSERT_TRUE(eventually([&] { return !coordinator->isAlive("Node2"); }));
    ASSERT_TRUE(upload(c, "during", during).ok());

    nodes[1]->start();
    ASSERT_TRUE(eventually([&] { return coordinator->stats().nodeRecoveries == 1; }));
    int onNode2 = 0;
    nodes[1]->node->listChunks([&](const string&, int64_t, int64_t) { ++onNode2; });
    EXPECT_EQ(onNode2, 10);

    nodes[0]->kill();
    nodes[2]->kill();
    EXPECT_EQ(download(c, "before"), before);
    EXPECT_EQ(download(c, "during"), during);
}

// Calls every method of both services generically, so new ones are covered too.
TEST_F(GrpcTest, EveryMethodRequiresTheToken)
{
    startCluster();
    ASSERT_TRUE(client(token).uploadFile("f", "x").ok());
    const auto* storageApi = storage::FileRequest::descriptor()->file()->FindServiceByName("StorageService");
    const auto* nodeApi = storage::PingRequest::descriptor()->file()->FindServiceByName("NodeService");
    ASSERT_TRUE(storageApi && nodeApi);
    const vector<pair<const google::protobuf::ServiceDescriptor*, string>> targets = {
        {storageApi, address()}, {nodeApi, "localhost:" + to_string(nodes[0]->port)}};

    for(const auto& [api, target] : targets)
    {
        for(const string& wrong : {string(), string("wrong"), token + "x"})
        {
            grpc::GenericStub stub(createAuthenticatedChannel(target, wrong));
            for(int i = 0; i < api->method_count(); ++i)
            {
                const string method = "/storage." + string(api->name()) + "/" + string(api->method(i)->name());
                grpc::ClientContext context;
                context.set_deadline(chrono::system_clock::now() + chrono::seconds(10));
                grpc::CompletionQueue queue;
                auto call = stub.PrepareCall(&context, method, &queue);
                void* tag;
                bool ok;
                call->StartCall(nullptr);
                queue.Next(&tag, &ok);
                grpc::Slice empty("");
                call->WriteLast(grpc::ByteBuffer(&empty, 1), {}, nullptr);
                queue.Next(&tag, &ok);
                grpc::ByteBuffer reply;
                call->Read(&reply, nullptr);
                queue.Next(&tag, &ok);
                grpc::Status status;
                call->Finish(&status, nullptr);
                queue.Next(&tag, &ok);
                EXPECT_EQ(status.error_code(), StatusCode::UNAUTHENTICATED) << method;
            }
        }
    }
    EXPECT_TRUE(coordinator->metadata().getMetadata("f")); // ResetCluster did not run
}

TEST_F(GrpcTest, Tls)
{
    const string certs = dir.path + "/certs";
    // Minimal self-signed certificate; scripts/gen_dev_certs.sh is exercised by
    // the integration test.
    const string command =
        "mkdir -p " + certs + " && openssl req -x509 -newkey rsa:2048 -nodes -days 1 "
        "-subj /CN=localhost -addext subjectAltName=DNS:localhost -keyout " + certs +
        "/k.pem -out " + certs + "/c.pem 2>/dev/null";
    ASSERT_EQ(system(command.c_str()), 0);
    setenv("TLS_ENABLED", "true", 1);
    setenv("TLS_CERT_FILE", (certs + "/c.pem").c_str(), 1);
    setenv("TLS_KEY_FILE", (certs + "/k.pem").c_str(), 1);
    setenv("TLS_CA_FILE", (certs + "/c.pem").c_str(), 1);
    startCluster();
    StorageClient c = client(token);
    ASSERT_TRUE(c.uploadFile("f", "secret").ok());
    string out;
    ASSERT_TRUE(c.downloadFile("f", out).ok());
    EXPECT_EQ(out, "secret");

    setenv("TLS_ENABLED", "false", 1);
    EXPECT_EQ(client(token).downloadFile("f", out).error_code(), StatusCode::UNAVAILABLE);
}
