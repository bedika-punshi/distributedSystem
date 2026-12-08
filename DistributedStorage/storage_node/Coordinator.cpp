#include "Coordinator.h"
#include "StatsManager.h"
#include <ctime>
#include <filesystem>
#include <iostream>

using namespace std;

static string getEnvOrDefault(const string& key,
                              const string& defaultValue)
{
    const char* value = getenv(key.c_str());
    return value ? string(value) : defaultValue;
}

Coordinator::Coordinator()
{
    node1Path = getEnvOrDefault("NODE1_PATH", "Node1");
    node2Path = getEnvOrDefault("NODE2_PATH", "Node2");
    node3Path = getEnvOrDefault("NODE3_PATH", "Node3");

    filesystem::create_directories(node1Path);
    filesystem::create_directories(node2Path);
    filesystem::create_directories(node3Path);

    nodes["Node1"] = new StorageNode("Node1", node1Path);
    nodes["Node2"] = new StorageNode("Node2", node2Path);
    nodes["Node3"] = new StorageNode("Node3", node3Path);

    hashRing.addNode("Node1");
    hashRing.addNode("Node2");
    hashRing.addNode("Node3");

    resetCluster();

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
        hashRing.getNodes(filename, 3);

    for(string nodeName : nodeNames)
    {
        if(isAlive(nodeName))
        {
            replicas.push_back(nodes[nodeName]);
        }
    }

    return replicas;
}

vector<string> Coordinator::getReplicaNodeNames(string filename)
{
    vector<string> replicaNames;

    vector<string> nodeNames =
        hashRing.getNodes(filename, 3);

    for(string nodeName : nodeNames)
    {
        if(isAlive(nodeName))
        {
            replicaNames.push_back(nodeName);
        }
    }

    return replicaNames;
}
void Coordinator::simulateFailure(string node)
{
    getStatsManager().incrementNodeFailures();
    heartbeatManager.markNodeDown(node);
}

bool Coordinator::isAlive(string node)
{
    return heartbeatManager.isNodeAlive(node);
}
static string formatTimestamp(time_t timeValue)
{
    tm localTime;
    localtime_r(&timeValue, &localTime);

    char buffer[64];
    strftime(buffer,
             sizeof(buffer),
             "%Y-%m-%d %H:%M:%S",
             &localTime);

    return string(buffer);
}

void Coordinator::addFileMetadata(
    string filename,
    long size,
    string checksum,
    vector<string> replicas,
    vector<string> chunkIds,
    int chunkCount)
{
    FileMetadata metadata;

    metadata.filename = filename;

    metadata.size = size;

    metadata.checksum = checksum;

    metadata.chunkCount = chunkCount;

    metadata.chunkIds = chunkIds;

    metadata.replicas = replicas;

    metadata.timestamp = formatTimestamp(time(nullptr));

    metadataManager.addMetadata(
        metadata);
}

bool Coordinator::getFileMetadata(
    string filename,
    FileMetadata& metadata)
{
    if(!metadataManager.exists(filename))
    {
        return false;
    }

    metadata = metadataManager.getMetadata(filename);
    return true;
}

void Coordinator::removeFileMetadata(
    string filename)
{
    metadataManager.removeMetadata(filename);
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

    cout << "Chunk count: "
         << metadata.chunkCount
         << endl;

    cout << "Chunk IDs: ";
    for(auto& chunkId : metadata.chunkIds)
    {
        cout << chunkId << " ";
    }

    cout << endl;

    cout << "Replicas: ";

    for(auto node :
        metadata.replicas)
    {
        cout << node << " ";
    }

    cout << endl;
}

vector<string> Coordinator::getAllFilenames()
{
    return metadataManager.getAllFilenames();
}

void Coordinator::recoverNode(string nodeName)
{
    heartbeatManager.markNodeUp(nodeName);
    cout << "\n" << nodeName << " recovered\n\n";

    cout << "Scanning metadata...\n\n";

    vector<string> allFiles = getAllFilenames();

    if(allFiles.empty())
    {
        cout << "No files to recover\n";
        return;
    }

    int recoveredCount = 0;

    for(string filename : allFiles)
    {
        if(!metadataManager.exists(filename))
        {
            continue;
        }

        FileMetadata metadata =
            metadataManager.getMetadata(filename);

        for(int i = 0; i < metadata.chunkCount; i++)
        {
            string chunkId =
                metadata.chunkIds[i];

            string chunkPath =
                filename + ".chunk_" +
                to_string(i);

            bool nodeHasChunk =
                false;

            for(auto replica : metadata.replicas)
            {
                if(replica == nodeName)
                {
                    if(nodes[nodeName] != nullptr)
                    {
                        string chunkContent =
                            nodes[replica]->readFile(
                                chunkPath);

                        if(!chunkContent.empty())
                        {
                            nodeHasChunk = true;
                            break;
                        }
                    }
                }
            }

            if(!nodeHasChunk)
            {
                for(auto replica : metadata.replicas)
                {
                    if(replica != nodeName &&
                       isAlive(replica))
                    {
                        cout << "Restoring chunk:\n"
                             << chunkPath
                             << "\n\n";

                        string chunkContent =
                            nodes[replica]->readFile(
                                chunkPath);

                        if(!chunkContent.empty())
                        {
                            nodes[nodeName]->uploadFile(
                                chunkPath,
                                chunkContent);

                            cout << "Copied from "
                                 << replica
                                 << " to "
                                 << nodeName
                                 << "\n\n";

                            recoveredCount++;
                            break;
                        }
                    }
                }
            }
        }
    }

    cout << "Recovery complete\n";
    cout << "Restored " << recoveredCount
         << " chunks\n";
}

void Coordinator::clearDirectory(const string& path)
{
    if (filesystem::exists(path))
    {
        for (const auto& entry : filesystem::directory_iterator(path))
        {
            filesystem::remove_all(entry.path());
        }
    }
}

void Coordinator::resetCluster()
{
    clearDirectory(node1Path);
    clearDirectory(node2Path);
    clearDirectory(node3Path);

    metadataManager.clear();
    getStatsManager().reset();

    heartbeatManager.markNodeDown("Node2");
    heartbeatManager.markNodeUp("Node1");
    heartbeatManager.markNodeUp("Node3");
    heartbeatManager.updatePreviousStatus();
}