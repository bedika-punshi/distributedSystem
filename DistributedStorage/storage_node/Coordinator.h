#ifndef COORDINATOR_H
#define COORDINATOR_H

#include "StorageNode.h"
#include "HashRing.h"
#include "HeartbeatManager.h"

#include <unordered_map>
#include <vector>

using namespace std;

class Coordinator
{
private:

    HashRing hashRing;

    HeartbeatManager heartbeatManager;

    unordered_map<string,
                  StorageNode*> nodes;

public:

    Coordinator();

    StorageNode* getNode(string filename);

    vector<StorageNode*> getReplicaNodes(string filename);

    void simulateFailure(string node);

    bool isAlive(string node);
};

#endif