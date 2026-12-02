#include "CustomModelLoader.h"
#include "../../main.h"
#include "CustomModelRegistry.h"
#include "ModelInfo.h"
#include "../TxdStore.h"
#include "../playerped.h"
#include "../vehicle.h"
#include "../object.h"
#include "../Entity/CPedGTA.h"
#include "../../net/netgame.h"
#include "../RW/RenderWare.h"

#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

extern CNetGame* pNetGame;

namespace
{
    using RwStreamOpenFn = void* (*)(int, int, const void*);
    using RwStreamCloseFn = int (*)(void*, void*);
    using RwStreamFindChunkFn = int (*)(void*, uint32_t, uint32_t*, uint32_t*);
    using RwTxdReadFn = void* (*)(void*);
    using RpClumpReadFn = void* (*)(void*);

    // GTA's TXD/clump readers expect the outer chunk header to be consumed:
    // they start by searching for the STRUCT chunk inside the asset. Opening a
    // file and calling them directly hands them the TEXDICTIONARY/CLUMP header
    // instead, so they reject every valid file.
    constexpr uint32_t rwID_CLUMP = 0x10;
    constexpr uint32_t rwID_TEXDICTIONARY = 0x16;
    constexpr auto kRetryDelay = std::chrono::seconds(3);

    struct tLoadedCustomSkin
    {
        void* txdDictionary{};
        void* clump{};
        std::string txdPath;
        std::string dffPath;
        int32_t internalModelId{-1};
        int32_t txdSlot{-1};
    };

    std::mutex g_loadedMutex;
    std::unordered_map<int32_t, tLoadedCustomSkin> g_loadedSkins;
    std::unordered_map<int32_t, int32_t> g_customToInternal;
    std::unordered_map<int32_t, std::chrono::steady_clock::time_point> g_retryAfter;

    bool IsRetryPostponed(int32_t modelId)
    {
        std::lock_guard<std::mutex> lock(g_loadedMutex);
        const auto it = g_retryAfter.find(modelId);
        return it != g_retryAfter.end() && std::chrono::steady_clock::now() < it->second;
    }

    void PostponeRetry(int32_t modelId)
    {
        std::lock_guard<std::mutex> lock(g_loadedMutex);
        g_retryAfter[modelId] = std::chrono::steady_clock::now() + kRetryDelay;
    }

    void ClearRetry(int32_t modelId)
    {
        std::lock_guard<std::mutex> lock(g_loadedMutex);
        g_retryAfter.erase(modelId);
    }

    bool LoadStreamAsset(const std::string& path, void* reader, bool isTxd,
                         void*& result, const char* assetName, int32_t modelId)
    {
        result = nullptr;
        if (path.empty() || !reader || !g_customModelRwApi.streamOpen ||
            !g_customModelRwApi.streamClose)
        {
            FLog("[VoltsModels] %s loader unavailable for skin %d", assetName, modelId);
            return false;
        }

        auto openStream = reinterpret_cast<RwStreamOpenFn>(g_customModelRwApi.streamOpen);
        auto closeStream = reinterpret_cast<RwStreamCloseFn>(g_customModelRwApi.streamClose);
        void* stream = openStream(2, 1, path.c_str()); // rwSTREAMFILENAME, rwSTREAMREAD
        if (!stream)
        {
            FLog("[VoltsModels] cannot open %s for skin %d: %s",
                 assetName, modelId, path.c_str());
            return false;
        }

        // Consume the outer chunk header first. Both the GTA and stock readers
        // begin by looking for the inner STRUCT chunk, mirroring
        // CFileLoader::LoadTxd / CFileLoader::LoadClumpFile.
        auto findChunk = reinterpret_cast<RwStreamFindChunkFn>(g_customModelRwApi.streamFindChunk);
        const uint32_t chunkType = isTxd ? rwID_TEXDICTIONARY : rwID_CLUMP;
        if (!findChunk || !findChunk(stream, chunkType, nullptr, nullptr))
        {
            closeStream(stream, nullptr);
            FLog("[VoltsModels] %s outer chunk not found for skin %d", assetName, modelId);
            return false;
        }

        // Prefer GTA's stream reader, but fall back to the standard RenderWare
        // reader when that symbol is not exported by this libGTASA build.
        if (isTxd)
            result = reinterpret_cast<RwTxdReadFn>(reader)(stream);
        else
            result = reinterpret_cast<RpClumpReadFn>(reader)(stream);

        closeStream(stream, nullptr);
        if (!result)
        {
            FLog("[VoltsModels] RenderWare rejected %s for skin %d", assetName, modelId);
            return false;
        }
        FLog("[VoltsModels] parsed %s for skin %d", assetName, modelId);
        return true;
    }

    int32_t FindFreeGtaModelSlot()
    {
        for (int32_t id = CModelInfo::NUM_MODEL_INFOS - 1; id >= 0; --id)
            if (CModelInfo::ms_modelInfoPtrs[id] == nullptr)
                return id;
        return -1;
    }

    bool RegisterSkinModel(int32_t customId, const tCustomModelInfo& info,
                           tLoadedCustomSkin& loaded)
    {
        if (!loaded.clump || !loaded.txdDictionary)
            return false;
        if (g_customToInternal.find(customId) != g_customToInternal.end())
            return true;

        if (info.baseId < 0 || info.baseId >= CModelInfo::NUM_MODEL_INFOS)
            return false;
        CPedModelInfo* baseInfo = CModelInfo::GetPedModelInfo(info.baseId);
        if (!baseInfo)
        {
            FLog("[VoltsModels] base model %d is not a registered ped for skin %d",
                 info.baseId, customId);
            return false;
        }

        const int32_t internalId = FindFreeGtaModelSlot();
        if (internalId < 0)
        {
            FLog("[VoltsModels] no free GTA model-table slot for skin %d", customId);
            return false;
        }

        char txdName[20]{};
        std::snprintf(txdName, sizeof(txdName), "vskin_%d", customId);
        CTxdStore::BindPool();
        const int32_t txdSlot = CTxdStore::AddTxdSlot(txdName, "generic", true);
        if (txdSlot < 0)
        {
            FLog("[VoltsModels] AddTxdSlot failed for skin %d", customId);
            return false;
        }
        if (!CTxdStore::ms_pTxdPool || txdSlot >= CTxdStore::ms_pTxdPool->m_nSize)
        {
            FLog("[VoltsModels] TXD pool unavailable for skin %d (slot=%d pool=%p size=%d)",
                 customId, txdSlot, static_cast<void*>(CTxdStore::ms_pTxdPool),
                 CTxdStore::ms_pTxdPool ? CTxdStore::ms_pTxdPool->m_nSize : -1);
            return false;
        }

        TxdDef* txdDef = CTxdStore::ms_pTxdPool->GetAt(txdSlot);
        if (!txdDef)
        {
            FLog("[VoltsModels] TXD slot %d is not allocated for skin %d", txdSlot, customId);
            return false;
        }

        txdDef->m_pRwDictionary = reinterpret_cast<uintptr_t*>(loaded.txdDictionary);
        txdDef->m_wRefsCount = 1;
        txdDef->m_wParentIndex = -1;

        // GTA expects pedestrian model infos to live in its fixed
        // ms_pedModelInfoStore, not in a heap allocation. A heap object may
        // look valid in the model pointer table but is outside the game's
        // managed ped-info pool and can be ignored by streaming/render paths.
        if (!CModelInfo::CanAddPedModel(internalId))
        {
            FLog("[VoltsModels] ped model-info store is full for skin %d (%zu/%d)",
                 customId, CModelInfo::ms_pedModelInfoStore.m_nCount,
                 CModelInfo::NUM_PED_MODEL_INFOS);
            return false;
        }

        CPedModelInfo* pedInfo = CModelInfo::AddPedModel(internalId);
        if (!pedInfo)
        {
            FLog("[VoltsModels] GTA could not allocate ped model-info for skin %d",
                 customId);
            return false;
        }

        *pedInfo = *baseInfo; // keep base animation, ped type and collision metadata
        pedInfo->m_pRwClump = nullptr;
        pedInfo->m_nRefCount = 0;
        pedInfo->m_nTxdIndex = static_cast<int16_t>(txdSlot);
        pedInfo->SetModelName(txdName);
        std::snprintf(pedInfo->m_modelName, sizeof(pedInfo->m_modelName),
                      "vskin_%d", customId);

        CTxdStore::PushCurrentTxd();
        CTxdStore::SetCurrentTxd(txdSlot);
        pedInfo->CClumpModelInfo__SetClump(reinterpret_cast<RpClump*>(loaded.clump));
        CTxdStore::PopCurrentTxd();

        if (pedInfo->m_pRwClump != reinterpret_cast<RwClump*>(loaded.clump))
        {
            FLog("[VoltsModels] GTA did not attach DFF clump for skin %d", customId);
            return false;
        }

        // AddPedModel already registered this pointer in ms_modelInfoPtrs.
        g_customToInternal.emplace(customId, internalId);
        loaded.internalModelId = internalId;
        loaded.txdSlot = txdSlot;
        FLog("[VoltsModels] registered custom skin %d -> GTA slot %d (base=%d, TXD=%d)",
             customId, internalId, info.baseId, txdSlot);
        return true;
    }

    void ApplyToExistingPlayers(int32_t customId, int32_t baseId)
    {
        if (!pNetGame)
            return;
        CPlayerPool* pool = pNetGame->GetPlayerPool();
        if (!pool)
            return;

        CLocalPlayer* local = pool->GetLocalPlayer();
        if (local)
        {
            CPlayerPed* ped = local->GetPlayerPed();
            if (ped && ped->GetCustomSkinId() == static_cast<uint32_t>(customId))
                ped->SetModelIndex(static_cast<uint32_t>(baseId));
        }

        for (PLAYERID playerId = 0; playerId < MAX_PLAYERS; ++playerId)
        {
            if (!pool->GetSlotState(playerId))
                continue;
            CRemotePlayer* remote = pool->GetAt(playerId);
            CPlayerPed* ped = remote ? remote->GetPlayerPed() : nullptr;
            if (ped && ped->GetCustomSkinId() == static_cast<uint32_t>(customId))
                ped->SetModelIndex(static_cast<uint32_t>(baseId));
        }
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
        tCustomModelInfo info{};
        std::string dffPath, txdPath;
        if (!CCustomModelRegistry::GetReadyModelFiles(modelId, info, dffPath, txdPath))
            continue;
        if (info.type != 1 ||
            modelId < CCustomModelRegistry::MIN_CUSTOM_SKIN_ID ||
            modelId > CCustomModelRegistry::MAX_CUSTOM_SKIN_ID)
            continue;
        if (IsRetryPostponed(modelId))
            continue;

        tLoadedCustomSkin loaded{};
        bool alreadyParsed = false;
        {
            std::lock_guard<std::mutex> lock(g_loadedMutex);
            const auto it = g_loadedSkins.find(modelId);
            if (it != g_loadedSkins.end())
            {
                loaded = it->second;
                alreadyParsed = true;
                if (it->second.internalModelId >= 0)
                    continue;
            }
        }

        if (!alreadyParsed)
        {
            void* txdReader = g_customModelRwApi.txdGtaStreamRead
                ? g_customModelRwApi.txdGtaStreamRead
                : g_customModelRwApi.txdStreamRead;
            void* clumpReader = g_customModelRwApi.clumpGtaStreamRead
                ? g_customModelRwApi.clumpGtaStreamRead
                : g_customModelRwApi.clumpStreamRead;

            if (!LoadStreamAsset(txdPath, txdReader, true,
                                 loaded.txdDictionary, "TXD", modelId) ||
                !LoadStreamAsset(dffPath, clumpReader, false,
                                 loaded.clump, "DFF", modelId))
            {
                PostponeRetry(modelId);
                continue;
            }
            loaded.txdPath = txdPath;
            loaded.dffPath = dffPath;
        }

        if (!RegisterSkinModel(modelId, info, loaded))
        {
            PostponeRetry(modelId);
            continue;
        }

        {
            std::lock_guard<std::mutex> lock(g_loadedMutex);
            g_loadedSkins[modelId] = loaded;
        }
        ClearRetry(modelId);
        ApplyToExistingPlayers(modelId, info.baseId);
    }
}

bool CCustomModelLoader::GetInternalModelId(int32_t customModelId, int32_t& internalModelId)
{
    std::lock_guard<std::mutex> lock(g_loadedMutex);
    const auto it = g_customToInternal.find(customModelId);
    if (it == g_customToInternal.end())
        return false;
    internalModelId = it->second;
    return true;
}

bool CCustomModelLoader::IsInternalModelId(int32_t internalModelId)
{
    std::lock_guard<std::mutex> lock(g_loadedMutex);
    for (const auto& entry : g_customToInternal)
        if (entry.second == internalModelId)
            return true;
    return false;
}

bool CCustomModelLoader::IsLoaded(int32_t modelId)
{
    std::lock_guard<std::mutex> lock(g_loadedMutex);
    const auto it = g_loadedSkins.find(modelId);
    return it != g_loadedSkins.end() && it->second.clump &&
           it->second.internalModelId >= 0;
}

size_t CCustomModelLoader::LoadedCount()
{
    std::lock_guard<std::mutex> lock(g_loadedMutex);
    size_t count = 0;
    for (const auto& entry : g_loadedSkins)
        if (entry.second.internalModelId >= 0)
            ++count;
    return count;
}
