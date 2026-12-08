#include "GrpcNodeClient.h"

#include "../Config.h"
#include "../Log.h"
#include "../Security.h"

#include <random>
#include <thread>

using namespace std;
using grpc::ClientContext;
using grpc::Status;
using grpc::StatusCode;

NodeClientOptions NodeClientOptions::fromEnv()
{
    NodeClientOptions o;
    o.rpcTimeout = chrono::milliseconds(envInt("NODE_RPC_TIMEOUT_MS", 3000, 10, 600000));
    o.pingTimeout = chrono::milliseconds(envInt("HEARTBEAT_TIMEOUT_MS", 500, 10, 60000));
    o.attempts = static_cast<int>(envInt("NODE_RPC_ATTEMPTS", 3, 1, 20));
    o.backoff = chrono::milliseconds(envInt("RETRY_BACKOFF_MS", 50, 1, 10000));
    o.token = envString("NODE_AUTH_TOKEN", "");
    return o;
}

static shared_ptr<grpc::Channel>
makeChannel(const string& address, const string& token)
{
    grpc::ChannelArguments args;
    args.SetMaxReceiveMessageSize(64 << 20);
    args.SetMaxSendMessageSize(64 << 20);
    args.SetInt(GRPC_ARG_USE_LOCAL_SUBCHANNEL_POOL, 1);
    // gRPC's defaults back off for up to two minutes and cache DNS for 30 s.
    // A restarted node (possibly with a new IP) must be noticed within about
    // one heartbeat.
    args.SetInt(GRPC_ARG_INITIAL_RECONNECT_BACKOFF_MS, 100);
    args.SetInt(GRPC_ARG_MIN_RECONNECT_BACKOFF_MS, 500);
    args.SetInt(GRPC_ARG_MAX_RECONNECT_BACKOFF_MS, 500);
    args.SetInt(GRPC_ARG_DNS_MIN_TIME_BETWEEN_RESOLUTIONS_MS, 500);
    return createAuthenticatedChannel(address, token, args);
}

GrpcNodeClient::GrpcNodeClient(string name, const string& address,
                               NodeClientOptions options)
    : name(std::move(name)), options(std::move(options)),
      dataChannel(makeChannel(address, this->options.token)),
      data(storage::NodeService::NewStub(dataChannel)),
      control(storage::NodeService::NewStub(makeChannel(address, this->options.token)))
{
}

NodeClient::Result GrpcNodeClient::call(const char* what, int attempts,
                                        const Call& rpc) const
{
    thread_local minstd_rand random{random_device{}()};
    auto backoff = options.backoff;
    for(int attempt = 1;; ++attempt)
    {
        ClientContext context;
        context.set_deadline(chrono::system_clock::now() + options.rpcTimeout);
        const Status status = rpc(context);
        if(status.ok()) return Result::Ok;
        if(status.error_code() == StatusCode::NOT_FOUND) return Result::NotFound;

        const bool transient = status.error_code() == StatusCode::UNAVAILABLE ||
                               status.error_code() == StatusCode::DEADLINE_EXCEEDED;
        if(!transient || attempt >= attempts)
        {
            logWarn(string(what) + " on " + name + " failed: " +
                    status.error_message());
            return transient ? Result::Unavailable : Result::Error;
        }
        const auto jitter = uniform_int_distribution<int64_t>(
            0, backoff.count() / 2)(random);
        this_thread::sleep_for(backoff + chrono::milliseconds(jitter));
        backoff *= 2;
    }
}

bool GrpcNodeClient::ping(string& instanceId)
{
    ClientContext context;
    const auto deadline = chrono::system_clock::now() + options.pingTimeout;
    context.set_deadline(deadline);
    storage::PingResponse response;
    const Status status = control->Ping(&context, {}, &response);
    if(!status.ok()) return false;
    if(response.node_name() != name)
    {
        logError("node at the address of " + name + " says it is " +
                 response.node_name());
        return false;
    }
    // The data connection may still be backing off after the node's failure.
    // Reporting the node as alive now would make its recovery fail at once.
    if(dataChannel->GetState(true) != GRPC_CHANNEL_READY)
    {
        grpc::experimental::ChannelResetConnectionBackoff(dataChannel.get());
        if(!dataChannel->WaitForConnected(deadline)) return false;
    }
    instanceId = response.instance_id();
    return true;
}

NodeClient::Result GrpcNodeClient::putChunk(const string& id,
                                            const string& content,
                                            const string& sha256)
{
    storage::PutChunkRequest request;
    request.set_chunk_id(id);
    request.set_data(content);
    request.set_sha256(sha256);
    return call("PutChunk", options.attempts, [&](ClientContext& context) {
        storage::PutChunkResponse response;
        return data->PutChunk(&context, request, &response);
    });
}

NodeClient::Result GrpcNodeClient::getChunk(const string& id, string& content)
{
    storage::ChunkRequest request;
    request.set_chunk_id(id);
    return call("GetChunk", 1, [&](ClientContext& context) {
        storage::GetChunkResponse response;
        Status status = data->GetChunk(&context, request, &response);
        if(status.ok()) content = std::move(*response.mutable_data());
        return status;
    });
}

NodeClient::Result GrpcNodeClient::deleteChunk(const string& id)
{
    storage::ChunkRequest request;
    request.set_chunk_id(id);
    return call("DeleteChunk", options.attempts, [&](ClientContext& context) {
        storage::DeleteChunkResponse response;
        return data->DeleteChunk(&context, request, &response);
    });
}

NodeClient::Result GrpcNodeClient::checksumChunk(const string& id, string& sha256)
{
    storage::ChunkRequest request;
    request.set_chunk_id(id);
    return call("VerifyChunk", options.attempts, [&](ClientContext& context) {
        storage::VerifyChunkResponse response;
        Status status = data->VerifyChunk(&context, request, &response);
        if(status.ok()) sha256 = response.sha256();
        return status;
    });
}

NodeClient::Result GrpcNodeClient::listChunks(vector<Entry>& chunks)
{
    return call("ListChunks", options.attempts, [&](ClientContext& context) {
        // Inventories can be long; allow more time than for one chunk.
        context.set_deadline(chrono::system_clock::now() + options.rpcTimeout * 20);
        chunks.clear();
        auto reader = control->ListChunks(&context, {});
        storage::ListChunksResponse batch;
        while(reader->Read(&batch))
        {
            for(const auto& entry : batch.chunks())
            {
                chunks.push_back({entry.chunk_id(), entry.size(),
                                  entry.age_seconds()});
            }
        }
        return reader->Finish();
    });
}
