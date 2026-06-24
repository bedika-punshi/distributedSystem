#include "Server.h"
#include "StorageNode.h"
#include <vector>
#include <iostream>
#include <sstream>
#include <thread>
#include <cstring>
#include "Coordinator.h"
#include <unistd.h>
#include <arpa/inet.h>


using namespace std;

void Server::startServer()
{
    int serverSocket;

    serverSocket = socket(AF_INET, SOCK_STREAM, 0);

    if(serverSocket < 0)
    {
        cout << "Socket creation failed\n";
        return;
    }

    cout << "Socket created successfully\n";

    sockaddr_in serverAddress;

    serverAddress.sin_family = AF_INET;
    serverAddress.sin_port = htons(8080);
    serverAddress.sin_addr.s_addr = INADDR_ANY;

    if(::bind(serverSocket,
              (sockaddr*)&serverAddress,
              sizeof(serverAddress)) < 0)
    {
        cout << "Bind failed\n";
        return;
    }

    cout << "Bind successful\n";

    if(listen(serverSocket,5) < 0)
    {
        cout << "Listen failed\n";
        return;
    }

    cout << "Server is listening on port 8080\n";

    while(true)
    {
        sockaddr_in clientAddress;
        socklen_t clientSize = sizeof(clientAddress);

        int clientSocket =
            accept(serverSocket,
                   (sockaddr*)&clientAddress,
                   &clientSize);

        if(clientSocket < 0)
        {
            cout << "Accept failed\n";
            continue;
        }

        cout << "Client connected successfully\n";

        thread t(&Server::handleClient,
                 this,
                 clientSocket);

        t.detach();
    }
}

void Server::handleClient(int clientSocket)
{
    char buffer[1024];

    int bytesReceived =
        recv(clientSocket,
             buffer,
             sizeof(buffer),
             0);

    if(bytesReceived > 0)
    {
        buffer[bytesReceived] = '\0';

        cout << "\nMessage from client:\n";
        cout << buffer << endl;

        string command(buffer);

        stringstream ss(command);

        string operation;
        string filename;
        string content;

        ss >> operation;
        ss >> filename;

        getline(ss, content);

        

        StorageNode* node =
            coordinator.getNode(filename);

        if(node == nullptr)
        {
            cout << "No live nodes available\n";
            close(clientSocket);
            return;
        }

        if(operation == "PUT")
        {
            if(content.size() > 0)
            {
                content.erase(0,1);
            }
            vector<StorageNode*> replicas =
        coordinator.getReplicaNodes(filename);

        for(auto replica : replicas)
            {
                replica->uploadFile(filename,
                                    content);
            }
        checksumManager.storeChecksum(filename,
                              content);
        }
        else if(operation == "GET")
        {
            string value;

            if(cache.get(filename,value))
            {
             cout << "Cache Hit\n";

             cout << value << endl;
            }
            else
            {
                cout << "Cache Miss\n";
                value = node->readFile(filename);

                if(checksumManager.verifyChecksum(filename,
                                  value))
                {
                    cout << "Checksum Verified\n";
                }
                else
                {
                    cout << "File Corrupted\n";
                }
                cache.put(filename,value);
                cout << value << endl;
                
            }
        }
        
        else if(operation == "DELETE")
        {
            node->deleteFile(filename);
        }
        else
        {
            cout << "Unknown command\n";
        }
    }

    close(clientSocket);
}