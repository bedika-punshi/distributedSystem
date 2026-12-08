#ifndef SECURITY_H
#define SECURITY_H

#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>

// TLS_ENABLED=true turns TLS on. Servers need TLS_CERT_FILE and TLS_KEY_FILE,
// clients need TLS_CA_FILE. Processes that are both use all three.
std::shared_ptr<grpc::ServerCredentials> serverCredentials();
std::shared_ptr<grpc::ChannelCredentials> channelCredentials();

// Creates a channel whose client interceptor adds "authorization: Bearer
// <token>" to every call. An empty token adds nothing.
std::shared_ptr<grpc::Channel>
createAuthenticatedChannel(const std::string& address, const std::string& token,
                           grpc::ChannelArguments args = {});

// Server side: every handler calls check() first. This is a guard rather than a
// gRPC server interceptor because interceptors of the C++ synchronous API
// cannot stop the handler from running, so a rejected DeleteFile would still
// delete. grpc_test.cpp calls every method of both services without a
// token, so a handler that forgets the guard fails the build.
class TokenAuth
{
public:
    explicit TokenAuth(std::string token) : token(std::move(token)) {}
    grpc::Status check(const grpc::ServerContext& context) const;
    bool enabled() const { return !token.empty(); }

private:
    const std::string token;
};

#endif
