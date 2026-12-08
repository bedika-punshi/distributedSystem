#include "Security.h"

#include "Config.h"

#include <grpcpp/support/client_interceptor.h>
#include <openssl/crypto.h>

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>

using namespace std;

namespace
{
string readFile(const char* variable)
{
    const string path = envString(variable, "");
    ifstream file(path, ios::binary);
    if(path.empty() || !file)
    {
        throw runtime_error(string(variable) +
                            " must name a readable file when TLS is enabled");
    }
    stringstream content;
    content << file.rdbuf();
    return content.str();
}

class TokenInterceptor final : public grpc::experimental::Interceptor
{
public:
    explicit TokenInterceptor(const string& header) : header(header) {}

    void Intercept(grpc::experimental::InterceptorBatchMethods* methods) override
    {
        using Hook = grpc::experimental::InterceptionHookPoints;
        if(methods->QueryInterceptionHookPoint(Hook::PRE_SEND_INITIAL_METADATA))
        {
            methods->GetSendInitialMetadata()->emplace("authorization", header);
        }
        methods->Proceed();
    }

private:
    const string header;
};

class TokenInterceptorFactory final
    : public grpc::experimental::ClientInterceptorFactoryInterface
{
public:
    explicit TokenInterceptorFactory(const string& token)
        : header("Bearer " + token) {}

    grpc::experimental::Interceptor*
    CreateClientInterceptor(grpc::experimental::ClientRpcInfo*) override
    {
        return new TokenInterceptor(header); // gRPC takes ownership
    }

private:
    const string header;
};
}

shared_ptr<grpc::ServerCredentials> serverCredentials()
{
    if(!envBool("TLS_ENABLED", false)) return grpc::InsecureServerCredentials();
    grpc::SslServerCredentialsOptions options;
    options.pem_key_cert_pairs.push_back(
        {readFile("TLS_KEY_FILE"), readFile("TLS_CERT_FILE")});
    return grpc::SslServerCredentials(options);
}

shared_ptr<grpc::ChannelCredentials> channelCredentials()
{
    if(!envBool("TLS_ENABLED", false)) return grpc::InsecureChannelCredentials();
    grpc::SslCredentialsOptions options;
    options.pem_root_certs = readFile("TLS_CA_FILE");
    return grpc::SslCredentials(options);
}

shared_ptr<grpc::Channel> createAuthenticatedChannel(const string& address,
                                                     const string& token,
                                                     grpc::ChannelArguments args)
{
    vector<unique_ptr<grpc::experimental::ClientInterceptorFactoryInterface>> list;
    if(!token.empty()) list.push_back(make_unique<TokenInterceptorFactory>(token));
    return grpc::experimental::CreateCustomChannelWithInterceptors(
        address, channelCredentials(), args, std::move(list));
}

grpc::Status TokenAuth::check(const grpc::ServerContext& context) const
{
    if(token.empty()) return grpc::Status::OK;
    const string expected = "Bearer " + token;
    const auto& metadata = context.client_metadata();
    const auto it = metadata.find("authorization");
    if(it != metadata.end() && it->second.size() == expected.size() &&
       CRYPTO_memcmp(it->second.data(), expected.data(), expected.size()) == 0)
    {
        return grpc::Status::OK;
    }
    return {grpc::StatusCode::UNAUTHENTICATED, "missing or invalid token"};
}
