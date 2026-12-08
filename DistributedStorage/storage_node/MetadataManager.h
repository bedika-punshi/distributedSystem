#ifndef METADATA_MANAGER_H
#define METADATA_MANAGER_H

#include <string>
#include <unordered_map>
#include <vector>

using namespace std;

struct FileMetadata
{
    string filename;

    long size;

    string checksum;

    string timestamp;

    int chunkCount;

    vector<string> chunkIds;

    vector<string> replicas;
};

class MetadataManager
{
private:

    unordered_map<string, FileMetadata>
        metadataTable;

public:

    void addMetadata(
        FileMetadata metadata);

    bool exists(
        string filename);

    FileMetadata getMetadata(
        string filename);

    void removeMetadata(
        string filename);

    void clear();

    vector<string> getAllFilenames();
};

#endif