#include "HeartbeatManager.h"

using namespace std;

HeartbeatManager::HeartbeatManager()
{
    nodeStatus["Node1"] = true;
    nodeStatus["Node2"] = true;
    nodeStatus["Node3"] = true;
}

void HeartbeatManager::markNodeDown(string node)
{
    nodeStatus[node] = false;
}

void HeartbeatManager::markNodeUp(string node)
{
    nodeStatus[node] = true;
}

bool HeartbeatManager::isNodeAlive(string node)
{
    return nodeStatus[node];
}