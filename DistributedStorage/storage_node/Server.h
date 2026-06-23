#ifndef SERVER_H
#define SERVER_H

class Server
{
public:
    void startServer();

    void handleClient(int clientSocket);
};

#endif