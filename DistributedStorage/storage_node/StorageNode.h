#ifndef STORAGE_NODE_H
#define STORAGE_NODE_H

#include <string>
#include <mutex>

using namespace std;

class StorageNode
{
private:

    string nodePath;

    static mutex fileMutex;

public:

    StorageNode(string path);

    string getName() const;

    void uploadFile(string filename,
                    string content);

    void downloadFile(string filename);

    void deleteFile(string filename);

    void listFiles();
    string readFile(string filename);
};

#endif