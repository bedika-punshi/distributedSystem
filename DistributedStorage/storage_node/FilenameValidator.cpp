#include "FilenameValidator.h"

#include "ChecksumManager.h"

using namespace std;

string filenameError(const string& filename)
{
    if(filename.empty())
    {
        return "filename is required";
    }
    if(filename.size() > 255)
    {
        return "filename is longer than 255 bytes";
    }
    if(filename == "." || filename.find("..") != string::npos)
    {
        return "filename must not be '.' or contain '..'";
    }
    for(unsigned char c : filename)
    {
        if(c == '/' || c == '\\')
        {
            return "filename must not contain path separators";
        }
        if(c < 0x20 || c == 0x7f)
        {
            return "filename must not contain control characters";
        }
    }
    return "";
}

bool isValidChunkId(const string& chunkId)
{
    if(chunkId.size() < 3 || chunkId.size() > 160)
    {
        return false;
    }
    for(char c : chunkId)
    {
        if(!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || c == '_'))
        {
            return false;
        }
    }
    return true;
}

string fileIdFor(const string& filename)
{
    return ChecksumManager::sha256(filename).substr(0, 32);
}

string makeChunkId(const string& fileId, int index, const string& chunkSha256)
{
    return fileId + "_" + to_string(index) + "_" + chunkSha256.substr(0, 32);
}
