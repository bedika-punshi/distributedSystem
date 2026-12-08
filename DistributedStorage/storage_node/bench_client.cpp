// Load generator used by scripts/benchmark.py. Prints one JSON object per phase.
//   bench_client load <clients> <file bytes> <files per client> <prefix>
//   bench_client fill <files> <file bytes> <prefix>
//   bench_client verify <files> <prefix>     downloads and checks every file
//   bench_client nodes | stats
#include "grpc_client/StorageClient.h"

#include <google/protobuf/util/json_util.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <random>
#include <thread>
#include <vector>

using namespace std;
using Clock = chrono::steady_clock;

namespace
{
double ms(Clock::duration d) { return chrono::duration<double, milli>(d).count(); }

// Incompressible content, different for every file.
string content(size_t size, uint64_t seed)
{
    mt19937_64 random(seed);
    string data((size + 7) / 8 * 8, '\0');
    for(size_t i = 0; i < data.size(); i += 8)
    {
        const uint64_t word = random();
        copy_n(reinterpret_cast<const char*>(&word), 8, &data[i]);
    }
    data.resize(size);
    return data;
}

// Nearest-rank percentile of sorted samples.
double percentile(const vector<double>& sorted, double p)
{
    const size_t rank = static_cast<size_t>(ceil(p / 100 * static_cast<double>(sorted.size())));
    return sorted[max<size_t>(rank, 1) - 1];
}

// Runs op(client, client index, i) `each` times on every thread.
template <typename Op>
bool phase(const char* name, int clients, int each, size_t bytes, Op op)
{
    vector<vector<double>> samples(static_cast<size_t>(clients));
    atomic<int> ready{0}, errors{0};
    atomic<bool> go{false};
    vector<thread> threads;
    for(int t = 0; t < clients; ++t)
    {
        threads.emplace_back([&, t] {
            StorageClient client = StorageClient::fromEnv();
            storage::StatsResponse warmup; // connect before the clock starts
            client.getStats(warmup);
            ++ready;
            while(!go) this_thread::yield();
            for(int i = 0; i < each; ++i)
            {
                const auto prepared = op(client, t, i);
                const auto start = Clock::now();
                const grpc::Status status = prepared();
                if(status.ok()) samples[static_cast<size_t>(t)].push_back(ms(Clock::now() - start));
                else if(errors++ == 0) cerr << name << ": " << status.error_message() << endl;
            }
        });
    }
    while(ready < clients) this_thread::yield();
    const auto start = Clock::now();
    go = true;
    for(auto& t : threads) t.join();
    const double seconds = ms(Clock::now() - start) / 1000;

    vector<double> all;
    for(auto& s : samples) all.insert(all.end(), s.begin(), s.end());
    sort(all.begin(), all.end());
    if(all.empty()) return false;
    printf("{\"phase\":\"%s\",\"clients\":%d,\"bytes\":%zu,\"operations\":%zu,\"errors\":%d,"
           "\"p50_ms\":%.3f,\"p95_ms\":%.3f,\"p99_ms\":%.3f,\"max_ms\":%.3f,"
           "\"ops_per_s\":%.2f,\"mb_per_s\":%.2f,\"seconds\":%.3f}\n",
           name, clients, bytes, all.size(), errors.load(), percentile(all, 50),
           percentile(all, 95), percentile(all, 99), all.back(),
           static_cast<double>(all.size()) / seconds,
           static_cast<double>(all.size() * bytes) / 1e6 / seconds, seconds);
    fflush(stdout);
    return errors == 0;
}

grpc::Status upload(StorageClient& client, const string& name, const string& data)
{
    size_t offset = 0;
    return client.uploadStream(name, [&] {
        string piece = data.substr(min(offset, data.size()), 1 << 20);
        offset += piece.size();
        return piece;
    });
}

grpc::Status download(StorageClient& client, const string& name)
{
    return client.downloadStream(name, [](const string&) {});
}

int load(int clients, size_t bytes, int each, const string& prefix)
{
    auto name = [&](int t, int i) { return prefix + "-" + to_string(t) + "-" + to_string(i); };
    // Content is generated outside the timed section. The wall clock of the
    // phase includes it, so throughput is slightly understated, never
    // overstated.
    bool ok = phase("upload", clients, each, bytes, [&](StorageClient& c, int t, int i) {
        auto data = make_shared<string>(content(bytes, static_cast<uint64_t>(t) * 1000003 + static_cast<uint64_t>(i)));
        return [&c, data, n = name(t, i)] { return upload(c, n, *data); };
    });
    for(const char* label : {"download_first", "download_repeat"})
    {
        ok &= phase(label, clients, each, bytes, [&](StorageClient& c, int t, int i) {
            return [&c, n = name(t, i)] { return download(c, n); };
        });
    }
    return ok ? 0 : 1;
}

template <typename Message>
int print(const grpc::Status& status, const Message& message)
{
    if(!status.ok())
    {
        cerr << status.error_message() << endl;
        return 1;
    }
    google::protobuf::util::JsonPrintOptions options;
    options.always_print_primitive_fields = true;
    options.preserve_proto_field_names = true;
    string json;
    if(!google::protobuf::util::MessageToJsonString(message, &json, options).ok()) return 1;
    cout << json << endl;
    return 0;
}
}

int main(int argc, char** argv)
{
    const vector<string> args(argv + 1, argv + argc);
    try
    {
        if(args.size() == 5 && args[0] == "load")
        {
            return load(stoi(args[1]), stoull(args[2]), stoi(args[3]), args[4]);
        }
        StorageClient client = StorageClient::fromEnv();
        if(args.size() == 4 && args[0] == "fill")
        {
            for(int i = 0; i < stoi(args[1]); ++i)
            {
                const auto status = upload(client, args[3] + to_string(i),
                                           content(stoull(args[2]), static_cast<uint64_t>(i)));
                if(!status.ok()) throw runtime_error(status.error_message());
            }
            return 0;
        }
        if(args.size() == 3 && args[0] == "verify")
        {
            for(int i = 0; i < stoi(args[1]); ++i)
            {
                const auto status = download(client, args[2] + to_string(i));
                if(!status.ok()) throw runtime_error(status.error_message());
            }
            return 0;
        }
        if(args.size() == 1 && args[0] == "nodes")
        {
            storage::NodesStatusResponse response;
            const auto status = client.getNodes(response);
            return print(status, response);
        }
        if(args.size() == 1 && args[0] == "stats")
        {
            storage::StatsResponse response;
            const auto status = client.getStats(response);
            return print(status, response);
        }
        cerr << "see the comment at the top of bench_client.cpp for usage" << endl;
        return 2;
    }
    catch(const exception& e)
    {
        cerr << e.what() << endl;
        return 1;
    }
}
