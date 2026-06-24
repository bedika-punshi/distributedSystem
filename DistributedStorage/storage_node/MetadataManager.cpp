#include "MetadataManager.h"

void MetadataManager::addMetadata(
    FileMetadata metadata)
{
    metadataTable[
        metadata.filename]
            = metadata;
}

bool MetadataManager::exists(
    string filename)
{
    return metadataTable.find(
        filename)
            != metadataTable.end();
}

FileMetadata MetadataManager::getMetadata(
    string filename)
{
    return metadataTable[filename];
}

void MetadataManager::removeMetadata(
    string filename)
{
    metadataTable.erase(
        filename);
}