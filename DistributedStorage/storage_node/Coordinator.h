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

    string node1Path;
    string node2Path;
    string node3Path;

    void clearDirectory(const string& path);

public:

    Coordinator();

    StorageNode* getNode(string filename);

    vector<StorageNode*> getReplicaNodes(string filename);

    vector<string> getReplicaNodeNames(string filename);

    void simulateFailure(string node);

    bool isAlive(string node);
    void addFileMetadata(
    string filename,
    long size,
    string checksum,
    vector<string> replicas,
    vector<string> chunkIds,
    int chunkCount);

    bool getFileMetadata(
    string filename,
    FileMetadata& metadata);

    void removeFileMetadata(
    string filename);

    void showMetadata(
    string filename);

    void recoverNode(
    string nodeName);

    void resetCluster();

    vector<string> getAllFilenames();
};

#endif