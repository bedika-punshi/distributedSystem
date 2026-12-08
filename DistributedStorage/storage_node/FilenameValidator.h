#ifndef FILENAME_VALIDATOR_H
#define FILENAME_VALIDATOR_H

#include <string>

// Client-supplied names never reach a filesystem path: files are addressed on
// disk by IDs derived from SHA-256. Validation is a second, independent layer.

// Returns an empty string if the name is acceptable, otherwise the reason.
std::string filenameError(const std::string& filename);

// True for IDs made by the coordinator: [0-9a-f_], 3 to 160 characters.
// Storage nodes refuse anything else.
bool isValidChunkId(const std::string& chunkId);

// Internal ID of a file: the first 128 bits of SHA-256(filename), in hex.
std::string fileIdFor(const std::string& filename);

// Deterministic chunk ID: same file name + position + content => same ID.
// Re-sending an upload is therefore idempotent, and a chunk is immutable: new
// content gets a new ID instead of overwriting the old one in place.
std::string makeChunkId(const std::string& fileId, int index,
                        const std::string& chunkSha256);

#endif
