#include "Murmur3.h"

namespace
{
uint64_t rotl(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }

uint64_t fmix(uint64_t k)
{
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53ULL;
    k ^= k >> 33;
    return k;
}

// Reads up to 8 bytes as little-endian regardless of host byte order.
uint64_t loadLE(const unsigned char* p, size_t n)
{
    uint64_t value = 0;
    for(size_t i = 0; i < n; ++i)
    {
        value |= static_cast<uint64_t>(p[i]) << (8 * i);
    }
    return value;
}
}

std::pair<uint64_t, uint64_t> murmur3_128(const void* data, size_t length,
                                          uint32_t seed)
{
    const auto* bytes = static_cast<const unsigned char*>(data);
    const uint64_t c1 = 0x87c37b91114253d5ULL;
    const uint64_t c2 = 0x4cf5ad432745937fULL;
    uint64_t h1 = seed;
    uint64_t h2 = seed;

    const size_t blocks = length / 16;
    for(size_t i = 0; i < blocks; ++i)
    {
        uint64_t k1 = loadLE(bytes + i * 16, 8);
        uint64_t k2 = loadLE(bytes + i * 16 + 8, 8);

        h1 ^= rotl(k1 * c1, 31) * c2;
        h1 = (rotl(h1, 27) + h2) * 5 + 0x52dce729;
        h2 ^= rotl(k2 * c2, 33) * c1;
        h2 = (rotl(h2, 31) + h1) * 5 + 0x38495ab5;
    }

    const unsigned char* tail = bytes + blocks * 16;
    const size_t rest = length % 16;
    if(rest > 8)
    {
        h2 ^= rotl(loadLE(tail + 8, rest - 8) * c2, 33) * c1;
    }
    if(rest > 0)
    {
        h1 ^= rotl(loadLE(tail, rest < 8 ? rest : 8) * c1, 31) * c2;
    }

    h1 ^= length;
    h2 ^= length;
    h1 += h2;
    h2 += h1;
    h1 = fmix(h1);
    h2 = fmix(h2);
    h1 += h2;
    h2 += h1;
    return {h1, h2};
}
