#pragma once

#include <cstddef>
#include <cstdint>

class CCustomModelLoader
{
public:
    static void ProcessReadyModels();
    static bool IsLoaded(int32_t modelId);
    static size_t LoadedCount();
};
