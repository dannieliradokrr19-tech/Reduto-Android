#include "CustomModelLoader.h"
#include "../../main.h"
#include "CustomModelRegistry.h"
#include "../RW/RenderWare.h"

#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
    using RwStreamOpenFn = void* (*)(int, int, const void*);
    using RwStreamCloseFn = int (*)(void*, void*);
    using RwTxdReadFn = void* (*)(void*);
    using RpClumpReadFn = void* (*)(void*);

    struct tLoadedCustomSkin
    {
        void* txdDictionary{};
        void* clump{};
        std::string txdPath;
        std::string dffPath;
    };

    std::mutex g_loadedMutex;
    std::unordered_map<int32_t, tLoadedCustomSkin> g_loadedSkins;

    bool LoadStreamAsset(const std::string& path, void* reader, void*& result,
                         const char* assetName, int32_t modelId)
    {
        result = nullptr;
        if (path.empty() || !reader || !g_customModelRwApi.streamOpen ||
            !g_customModelRwApi.streamClose)
        {
            FLog("[VoltsModels] %s loader unavailable for skin %d",
                 assetName, modelId);
            return false;
        }

        auto openStream = reinterpret_cast<RwStreamOpenFn>(
            g_customModelRwApi.streamOpen);
        auto closeStream = reinterpret_cast<RwStreamCloseFn>(
            g_customModelRwApi.streamClose);

        // RenderWare enum values: rwSTREAMFILENAME=2, rwSTREAMREAD=1.
        void* stream = openStream(2, 1, path.c_str());
        if (!stream)
        {
            FLog("[VoltsModels] cannot open %s for skin %d: %s",
                 assetName, modelId, path.c_str());
            return false;
        }

        if (reader == g_customModelRwApi.txdGtaStreamRead)
            result = reinterpret_cast<RwTxdReadFn>(reader)(stream);
        else
            result = reinterpret_cast<RpClumpReadFn>(reader)(stream);

        closeStream(stream, nullptr);
        if (!result)
        {
            FLog("[VoltsModels] RenderWare rejected %s for skin %d",
                 assetName, modelId);
            return false;
        }

        FLog("[VoltsModels] parsed %s for skin %d", assetName, modelId);
        return true;
    }
}

void CCustomModelLoader::ProcessReadyModels()
{
    if (!IsCustomModelRwApiReady())
        return;

    std::vector<int32_t> modelIds;
    CCustomModelRegistry::GetReadySkinIds(modelIds);
    for (const int32_t modelId : modelIds)
    {
        {
            std::lock_guard<std::mutex> lock(g_loadedMutex);
            if (g_loadedSkins.find(modelId) != g_loadedSkins.end())
                continue;
        }

        tCustomModelInfo info{};
        std::string dffPath;
        std::string txdPath;
        if (!CCustomModelRegistry::GetReadyModelFiles(
                modelId, info, dffPath, txdPath))
            continue;

        if (info.type != 1 ||
            modelId < CCustomModelRegistry::MIN_CUSTOM_SKIN_ID ||
            modelId > CCustomModelRegistry::MAX_CUSTOM_SKIN_ID)
            continue;

        tLoadedCustomSkin loaded{};
        if (!LoadStreamAsset(txdPath, g_customModelRwApi.txdGtaStreamRead,
                             loaded.txdDictionary, "TXD", modelId))
            continue;

        if (!LoadStreamAsset(dffPath, g_customModelRwApi.clumpGtaStreamRead,
                             loaded.clump, "DFF", modelId))
        {
            loaded.txdPath = txdPath;
            std::lock_guard<std::mutex> lock(g_loadedMutex);
            g_loadedSkins.emplace(modelId, std::move(loaded));
            continue;
        }

        loaded.txdPath = txdPath;
        loaded.dffPath = dffPath;
        {
            std::lock_guard<std::mutex> lock(g_loadedMutex);
            g_loadedSkins.emplace(modelId, std::move(loaded));
        }

        FLog("[VoltsModels] skin %d DFF/TXD parsed and retained (base=%d); "
             "ped-model registration remains pending",
             modelId, info.baseId);
    }
}

bool CCustomModelLoader::IsLoaded(int32_t modelId)
{
    std::lock_guard<std::mutex> lock(g_loadedMutex);
    const auto it = g_loadedSkins.find(modelId);
    return it != g_loadedSkins.end() && it->second.clump != nullptr;
}

size_t CCustomModelLoader::LoadedCount()
{
    std::lock_guard<std::mutex> lock(g_loadedMutex);
    return g_loadedSkins.size();
}
