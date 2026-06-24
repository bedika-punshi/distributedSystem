#include "StorageNode.h"

#include <iostream>
#include <fstream>
#include <filesystem>

using namespace std;

mutex StorageNode::fileMutex;

StorageNode::StorageNode(string path)
{
    nodePath = path;
}

void StorageNode::uploadFile(string filename,
                             string content)
{
    lock_guard<mutex> lock(fileMutex);

    string fullPath = nodePath + "/" + filename;

    ofstream file(fullPath);

    if(file.is_open())
    {
        file << content;

        file.close();

        cout << "Upload successful to "
             << nodePath
             << endl;
    }
}

void StorageNode::downloadFile(string filename)
{
    lock_guard<mutex> lock(fileMutex);

    string fullPath = nodePath + "/" + filename;

    ifstream file(fullPath);

    if(file.is_open())
    {
        string line;

        while(getline(file,line))
        {
            cout << line << endl;
        }

        file.close();
    }
    else
    {
        cout << "File not found\n";
    }
}

void StorageNode::deleteFile(string filename)
{
    lock_guard<mutex> lock(fileMutex);

    string fullPath = nodePath + "/" + filename;

    if(remove(fullPath.c_str())==0)
    {
        cout << "Deleted successfully\n";
    }
    else
    {
        cout << "File not found\n";
    }
}

void StorageNode::listFiles()
{
    lock_guard<mutex> lock(fileMutex);

    for(auto &entry :
        filesystem::directory_iterator(nodePath))
    {
        cout << entry.path().filename()
             << endl;
    }
}
string StorageNode::readFile(string filename)
{
    lock_guard<mutex> lock(fileMutex);

    string fullPath =
        nodePath + "/" + filename;

    ifstream file(fullPath);

    string content;
    string line;

    while(getline(file,line))
    {
        content += line;
    }

    file.close();

    return content;
}