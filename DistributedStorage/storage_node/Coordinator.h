#ifndef COORDINATOR_H
#define COORDINATOR_H

#include "StorageNode.h"
#include "HashRing.h"
#include "HeartbeatManager.h"
#include "MetadataManager.h"
#include <unordered_map>
#include <vector>

using namespace std;

class Coordinator
{
private:

    HashRing hashRing;

    HeartbeatManager heartbeatManager;
    MetadataManager metadataManager;
    unordered_map<string,
                  StorageNode*> nodes;

public:

    Coordinator();

    StorageNode* getNode(string filename);

    vector<StorageNode*> getReplicaNodes(string filename);

    void simulateFailure(string node);

    bool isAlive(string node);
    void addFileMetadata(
    string filename,
    long size,
    string checksum,
    vector<string> replicas);

    bool getFileMetadata(
    string filename,
    FileMetadata& metadata);

    void showMetadata(
    string filename);
};

#endif