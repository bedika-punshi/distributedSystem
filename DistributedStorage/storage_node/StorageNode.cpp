#include "StorageNode.h"

#include "ChecksumManager.h"
#include "FilenameValidator.h"
#include "Log.h"
#include "Murmur3.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <random>
#include <stdexcept>

using namespace std;
namespace fs = std::filesystem;

namespace
{
string randomId()
{
    random_device device;
    string out;
    for(int i = 0; i < 4; ++i) out += to_string(device()) + "-";
    return out;
}

struct Fd
{
    int fd;
    explicit Fd(int fd) : fd(fd) {}
    ~Fd() { if(fd >= 0) ::close(fd); }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
};

bool syncDirectory(const string& path)
{
    Fd dir(::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    return dir.fd >= 0 && ::fsync(dir.fd) == 0;
}

StorageNode::Result readAll(const string& path, string& data)
{
    Fd file(::open(path.c_str(), O_RDONLY | O_CLOEXEC));
    if(file.fd < 0)
    {
        return errno == ENOENT ? StorageNode::Result::NotFound
                               : StorageNode::Result::IoError;
    }
    struct stat info{};
    if(::fstat(file.fd, &info) != 0) return StorageNode::Result::IoError;
    data.resize(static_cast<size_t>(info.st_size));
    size_t done = 0;
    while(done < data.size())
    {
        ssize_t n = ::read(file.fd, data.data() + done, data.size() - done);
        if(n < 0 && errno == EINTR) continue;
        if(n < 0) return StorageNode::Result::IoError;
        if(n == 0) break;
        done += static_cast<size_t>(n);
    }
    data.resize(done);
    return StorageNode::Result::Ok;
}
}

StorageNode::StorageNode(string name, string path)
    : nodeName(std::move(name)), nodePath(std::move(path)), instanceId(randomId())
{
    fs::remove_all(nodePath + "/tmp"); // leftovers of interrupted writes
    fs::create_directories(nodePath + "/tmp");
    fs::create_directories(nodePath + "/chunks");
}

shared_mutex& StorageNode::lockFor(const string& id) const
{
    return stripes[stableHash(id) % stripes.size()];
}

string StorageNode::chunkDir(const string& id) const
{
    static const char* hex = "0123456789abcdef";
    unsigned shard = stableHash(id) & 0xff;
    return nodePath + "/chunks/" + hex[shard >> 4] + hex[shard & 15];
}

string StorageNode::chunkPath(const string& id) const
{
    return chunkDir(id) + "/" + id;
}

bool StorageNode::writeAtomically(const string& id, const string& data) const
{
    static atomic<uint64_t> counter{0};
    const string temp = nodePath + "/tmp/" + to_string(++counter);
    const string dir = chunkDir(id);

    auto write = [&] {
        Fd file(::open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600));
        if(file.fd < 0) return false;
        size_t done = 0;
        while(done < data.size())
        {
            ssize_t n = ::write(file.fd, data.data() + done, data.size() - done);
            if(n < 0 && errno == EINTR) continue;
            if(n <= 0) return false;
            done += static_cast<size_t>(n);
        }
        return ::fsync(file.fd) == 0;
    };

    error_code error;
    const bool newDir = fs::create_directories(dir, error);
    if(error || !write() || ::rename(temp.c_str(), chunkPath(id).c_str()) != 0 ||
       !syncDirectory(dir) || (newDir && !syncDirectory(nodePath + "/chunks")))
    {
        logError("cannot write chunk " + id + ": " + strerror(errno));
        ::unlink(temp.c_str());
        return false;
    }
    return true;
}

StorageNode::Result StorageNode::putChunk(const string& id, const string& data,
                                          const string& sha256)
{
    if(!isValidChunkId(id)) return Result::InvalidId;
    if(!ChecksumManager::verify(data, sha256)) return Result::BadChecksum;

    unique_lock lock(lockFor(id));
    string existing;
    if(readAll(chunkPath(id), existing) == Result::Ok && existing == data)
    {
        return Result::Ok;
    }
    return writeAtomically(id, data) ? Result::Ok : Result::IoError;
}

StorageNode::Result StorageNode::getChunk(const string& id, string& data) const
{
    if(!isValidChunkId(id)) return Result::InvalidId;
    shared_lock lock(lockFor(id));
    return readAll(chunkPath(id), data);
}

StorageNode::Result StorageNode::deleteChunk(const string& id)
{
    if(!isValidChunkId(id)) return Result::InvalidId;
    unique_lock lock(lockFor(id));
    if(::unlink(chunkPath(id).c_str()) == 0)
    {
        return syncDirectory(chunkDir(id)) ? Result::Ok : Result::IoError;
    }
    return errno == ENOENT ? Result::NotFound : Result::IoError;
}

StorageNode::Result StorageNode::checksumChunk(const string& id, string& sha256,
                                               int64_t& size) const
{
    string data;
    Result result = getChunk(id, data);
    if(result == Result::Ok)
    {
        sha256 = ChecksumManager::sha256(data);
        size = static_cast<int64_t>(data.size());
    }
    return result;
}

void StorageNode::listChunks(
    const function<void(const string&, int64_t, int64_t)>& visit) const
{
    // Lock-free: files appear and disappear atomically, and the coordinator
    // re-checks every chunk before acting on this listing.
    const time_t now = time(nullptr);
    for(auto shard = fs::directory_iterator(nodePath + "/chunks");
        shard != fs::directory_iterator(); ++shard)
    {
        if(!shard->is_directory()) continue;
        for(const auto& entry : fs::directory_iterator(shard->path()))
        {
            struct stat info{};
            const string id = entry.path().filename().string();
            if(isValidChunkId(id) && ::stat(entry.path().c_str(), &info) == 0)
            {
                visit(id, info.st_size, max<int64_t>(0, now - info.st_mtime));
            }
        }
    }
}
