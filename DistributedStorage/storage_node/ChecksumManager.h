#ifndef CHECKSUM_MANAGER_H
#define CHECKSUM_MANAGER_H

#include <string>
#include <unordered_map>

using namespace std;

class ChecksumManager
{
private:

    unordered_map<string,size_t> checksums;

public:

    void storeChecksum(string filename,
                       string content);

    bool verifyChecksum(string filename,
                        string content);
};

#endif