#ifndef SERVER_H
#define SERVER_H
#include "LRUCache.h"
#include "ChecksumManager.h"
#include "Coordinator.h"

class Server
{
private:
    Coordinator coordinator;
    LRUCache cache{5};
    ChecksumManager checksumManager;

public:
    void startServer();

    void handleClient(int clientSocket);
};

#endif