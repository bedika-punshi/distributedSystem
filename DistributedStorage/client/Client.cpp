#include <iostream>
#include <unistd.h>
#include <arpa/inet.h>
#include <cstring>

using namespace std;

int main()
{
    int clientSocket;

    clientSocket = socket(AF_INET, SOCK_STREAM, 0);

    if(clientSocket < 0)
    {
        cout << "Socket creation failed\n";
        return 1;
    }

    sockaddr_in serverAddress;

    serverAddress.sin_family = AF_INET;
    serverAddress.sin_port = htons(8080);
    serverAddress.sin_addr.s_addr = INADDR_ANY;

    if(connect(clientSocket,
               (sockaddr*)&serverAddress,
               sizeof(serverAddress)) < 0)
    {
        cout << "Connection failed\n";
        return 1;
    }

    cout << "Connected to server successfully\n";
    string message;

cout<<"Enter command:\n";


getline(cin,message);

send(clientSocket,
     message.c_str(),
     message.length(),
     0);

    close(clientSocket);

    return 0;
}