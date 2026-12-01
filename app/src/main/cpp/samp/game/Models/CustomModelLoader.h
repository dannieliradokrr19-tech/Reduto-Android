#pragma once

#include <cstddef>
#include <cstdint>

class CCustomModelLoader
{
public:
    static void ProcessReadyModels();
    static bool IsLoaded(int32_t modelId);
    static size_t LoadedCount();
    static bool GetInternalModelId(int32_t customModelId, int32_t& internalModelId);
    static bool IsInternalModelId(int32_t internalModelId);
};
