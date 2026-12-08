#include "ChecksumManager.h"

#include <openssl/evp.h>

#include <stdexcept>

using namespace std;

void ChecksumManager::Stream::Free::operator()(evp_md_ctx_st* ctx) const
{
    EVP_MD_CTX_free(ctx);
}

ChecksumManager::Stream::Stream() : ctx(EVP_MD_CTX_new())
{
    if(!ctx || EVP_DigestInit_ex(ctx.get(), EVP_sha256(), nullptr) != 1)
    {
        throw runtime_error("SHA-256 initialisation failed");
    }
}

void ChecksumManager::Stream::update(string_view data)
{
    if(EVP_DigestUpdate(ctx.get(), data.data(), data.size()) != 1)
    {
        throw runtime_error("SHA-256 update failed");
    }
}

string ChecksumManager::Stream::finish()
{
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int length = 0;
    if(EVP_DigestFinal_ex(ctx.get(), digest, &length) != 1)
    {
        throw runtime_error("SHA-256 finalisation failed");
    }
    static const char* hex = "0123456789abcdef";
    string out;
    out.reserve(length * 2);
    for(unsigned int i = 0; i < length; ++i)
    {
        out += hex[digest[i] >> 4];
        out += hex[digest[i] & 15];
    }
    return out;
}

string ChecksumManager::sha256(string_view data)
{
    Stream stream;
    stream.update(data);
    return stream.finish();
}

bool ChecksumManager::verify(string_view data, const string& expected)
{
    return sha256(data) == expected;
}
