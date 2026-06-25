#ifndef HEARTBEAT_MANAGER_H
#define HEARTBEAT_MANAGER_H

#include <unordered_map>
#include <string>

using namespace std;

class HeartbeatManager
{
private:

    unordered_map<string,bool> nodeStatus;
    unordered_map<string,bool> previousStatus;

public:

    HeartbeatManager();

    void markNodeDown(string node);

    void markNodeUp(string node);

    bool isNodeAlive(string node);

    bool hasNodeRecovered(string node);

    void updatePreviousStatus();
};

#endif