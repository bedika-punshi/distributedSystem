#ifndef SERVER_RUNNER_H
#define SERVER_RUNNER_H

#include "Log.h"

#include <grpcpp/grpcpp.h>

#include <chrono>
#include <csignal>
#include <memory>
#include <stdexcept>
#include <string>

// Call first in main(), before any thread exists, so that every thread inherits
// the mask and SIGTERM/SIGINT are only consumed by serveUntilSignal().
inline sigset_t blockStopSignals()
{
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &signals, nullptr);
    return signals;
}

// Starts the server, waits for SIGTERM/SIGINT and drains running calls.
inline void serveUntilSignal(grpc::ServerBuilder& builder,
                             const std::string& address, const sigset_t& signals)
{
    std::unique_ptr<grpc::Server> server = builder.BuildAndStart();
    if(!server)
    {
        throw std::runtime_error("cannot listen on " + address);
    }
    logInfo("listening on " + address);
    int signal = 0;
    sigwait(&signals, &signal);
    logInfo("shutting down");
    server->Shutdown(std::chrono::system_clock::now() + std::chrono::seconds(5));
    server->Wait();
}

#endif
