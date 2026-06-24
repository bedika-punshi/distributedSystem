#include "ChecksumManager.h"

#include <functional>

using namespace std;

void ChecksumManager::storeChecksum(string filename,
                                    string content)
{
    size_t hashValue =
        hash<string>{}(content);

    checksums[filename] = hashValue;
}

bool ChecksumManager::verifyChecksum(string filename,
                                     string content)
{
    size_t hashValue =
        hash<string>{}(content);

    return checksums[filename] == hashValue;
}