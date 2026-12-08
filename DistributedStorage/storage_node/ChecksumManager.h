#ifndef CHECKSUM_MANAGER_H
#define CHECKSUM_MANAGER_H

#include <memory>
#include <string>
#include <string_view>

struct evp_md_ctx_st;

// SHA-256 checksums. The functions are stateless and therefore thread-safe;
// the expected values are persisted by MetadataManager.
class ChecksumManager
{
public:
    static std::string sha256(std::string_view data); // lowercase hex
    static bool verify(std::string_view data, const std::string& expected);

    // Incremental SHA-256 for data that is never held in memory at once.
    // One instance must not be used by several threads.
    class Stream
    {
    public:
        Stream();
        void update(std::string_view data);
        std::string finish();

    private:
        struct Free { void operator()(evp_md_ctx_st* ctx) const; };
        std::unique_ptr<evp_md_ctx_st, Free> ctx;
    };
};

#endif
