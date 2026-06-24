#include "Coordinator.h"
#include <ctime>
#include <iostream>

using namespace std;

Coordinator::Coordinator()
{
    nodes["Node1"] = new StorageNode("Node1");
    nodes["Node2"] = new StorageNode("Node2");
    nodes["Node3"] = new StorageNode("Node3");

    hashRing.addNode("Node1");
    hashRing.addNode("Node2");
    hashRing.addNode("Node3");
    heartbeatManager.markNodeDown("Node2");

cout << "Node1 alive = "
     << isAlive("Node1")
     << endl;

cout << "Node2 alive = "
     << isAlive("Node2")
     << endl;

cout << "Node3 alive = "
     << isAlive("Node3")
     << endl;
}
StorageNode* Coordinator::getNode(string filename)
{
    string nodeName =
        hashRing.getNode(filename);

    if(isAlive(nodeName))
    {
        cout << nodeName
             << " is alive\n";

        return nodes[nodeName];
    }

    cout << nodeName
         << " is down\n";

    vector<string> replicas =
    {
        "Node1",
        "Node2",
        "Node3"
    };

    for(string replica : replicas)
    {
        if(isAlive(replica))
        {
            cout << "Failover to "
                 << replica
                 << endl;

            return nodes[replica];
        }
    }

    return nullptr;
}

vector<StorageNode*> Coordinator::getReplicaNodes(string filename)
{
    vector<StorageNode*> replicas;

    vector<string> nodeNames =
    {
        "Node1",
        "Node2",
        "Node3"
    };

    for(string nodeName : nodeNames)
    {
        if(isAlive(nodeName))
        {
            replicas.push_back(nodes[nodeName]);
        }
    }

    return replicas;
}
void Coordinator::simulateFailure(string node)
{
    heartbeatManager.markNodeDown(node);
}

bool Coordinator::isAlive(string node)
{
    return heartbeatManager.isNodeAlive(node);
}
void Coordinator::addFileMetadata(
    string filename,
    long size,
    string checksum,
    vector<string> replicas)
{
    FileMetadata metadata;

    metadata.filename = filename;

    metadata.size = size;

    metadata.checksum = checksum;

    metadata.replicas = replicas;

    metadata.timestamp =
        to_string(time(nullptr));

    metadataManager.addMetadata(
        metadata);
}
void Coordinator::showMetadata(
    string filename)
{
    if(!metadataManager.exists(
        filename))
    {
        cout << "Metadata not found\n";

        return;
    }

    FileMetadata metadata =
        metadataManager.getMetadata(
            filename);

    cout << "\n----- METADATA -----\n";

    cout << "Filename: "
         << metadata.filename
         << endl;

    cout << "Size: "
         << metadata.size
         << endl;

    cout << "Checksum: "
         << metadata.checksum
         << endl;

    cout << "Timestamp: "
         << metadata.timestamp
         << endl;

    cout << "Replicas: ";

    for(auto node :
        metadata.replicas)
    {
        cout << node << " ";
    }

    cout << endl;
}