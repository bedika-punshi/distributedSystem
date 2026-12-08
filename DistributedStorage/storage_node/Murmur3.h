#ifndef MURMUR3_H
#define MURMUR3_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

// MurmurHash3_x64_128 (Austin Appleby, public domain). Unlike std::hash its
// output is fixed by the algorithm, so placement survives restarts and does
// not depend on the compiler, standard library or CPU.
std::pair<uint64_t, uint64_t> murmur3_128(const void* data, size_t length,
                                          uint32_t seed = 0);

inline uint64_t stableHash(const std::string& key)
{
    return murmur3_128(key.data(), key.size()).first;
}

#endif
