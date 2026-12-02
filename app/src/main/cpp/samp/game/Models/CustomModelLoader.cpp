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
#include <cstddef>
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
    using RwTextureReadFn = void* (*)(const char*, const char*);
    using RwTextureFindFn = void* (*)(const char*);
    using RwTextureGetReadCallBackFn = RwTextureReadFn (*)();
    using RwTextureSetReadCallBackFn = RwTextureReadFn (*)(RwTextureReadFn);
    using RwTextureGetFindCallBackFn = RwTextureFindFn (*)();
    using RwTextureSetFindCallBackFn = RwTextureFindFn (*)(RwTextureFindFn);
    using RwTexDictionaryFindNamedTextureFn = void* (*)(void*, const char*);
    using RwFrameCreateFn = void* (*)();
    using RwFrameAddChildFn = void* (*)(void*, void*);
    using RwFrameUpdateObjectsFn = void* (*)(void*);
    using RpClumpForAllAtomicsFn = void* (*)(void*, void* (*)(void*, void*), void*);
    using RpMorphTargetCalcBoundingSphereFn = void (*)(const void*, void*);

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

    // Mobile GTA resolves streamed material textures through the engine's
    // texture databases, not through the RwTexDictionary held in a TXD slot.
    // A custom TXD has no .idx database, and registering the empty slot made
    // CTxdStore::SetCurrentTxd push a null database, crashing every later
    // texture lookup at TextureDatabaseRuntime::GetTexture. Instead, chain the
    // RenderWare texture-read callback and answer from our parsed dictionaries.
    std::vector<void*> g_customTxdDictionaries;
    RwTextureReadFn g_previousTextureRead = nullptr;
    RwTextureFindFn g_previousTextureFind = nullptr;
    bool g_textureCallbackInstalled = false;

    void* FindCustomTexture(const char* name)
    {
        if (name == nullptr || name[0] == '\0')
            return nullptr;
        auto find = reinterpret_cast<RwTexDictionaryFindNamedTextureFn>(
            g_customModelRwApi.texDictionaryFindNamedTexture);
        if (!find)
            return nullptr;

        std::lock_guard<std::mutex> lock(g_loadedMutex);
        for (void* dictionary : g_customTxdDictionaries)
        {
            if (void* texture = find(dictionary, name))
                return texture;
        }
        return nullptr;
    }

    void* CustomTextureRead(const char* name, const char* mask)
    {
        if (void* texture = FindCustomTexture(name))
            return texture;
        return g_previousTextureRead ? g_previousTextureRead(name, mask) : nullptr;
    }

    void* CustomTextureFind(const char* name)
    {
        if (void* texture = FindCustomTexture(name))
            return texture;
        return g_previousTextureFind ? g_previousTextureFind(name) : nullptr;
    }

    void InstallTextureReadCallback()
    {
        if (g_textureCallbackInstalled)
            return;
        if (!g_customModelRwApi.textureGetReadCallBack ||
            !g_customModelRwApi.textureSetReadCallBack ||
            !g_customModelRwApi.textureGetFindCallBack ||
            !g_customModelRwApi.textureSetFindCallBack)
        {
            FLog("[VoltsModels] RenderWare texture callbacks unavailable");
            return;
        }

        auto getRead = reinterpret_cast<RwTextureGetReadCallBackFn>(
            g_customModelRwApi.textureGetReadCallBack);
        auto setRead = reinterpret_cast<RwTextureSetReadCallBackFn>(
            g_customModelRwApi.textureSetReadCallBack);
        auto getFind = reinterpret_cast<RwTextureGetFindCallBackFn>(
            g_customModelRwApi.textureGetFindCallBack);
        auto setFind = reinterpret_cast<RwTextureSetFindCallBackFn>(
            g_customModelRwApi.textureSetFindCallBack);

        // RwTextureRead checks the find callback first and only falls back to
        // the read callback, so both must be chained.
        g_previousTextureFind = getFind();
        g_previousTextureRead = getRead();
        setFind(&CustomTextureFind);
        setRead(&CustomTextureRead);
        g_textureCallbackInstalled = true;
        FLog("[VoltsModels] texture callbacks installed (find=%p read=%p)",
             reinterpret_cast<void*>(g_previousTextureFind),
             reinterpret_cast<void*>(g_previousTextureRead));
    }

    void AddTextureDictionary(void* dictionary)
    {
        if (!dictionary)
            return;
        std::lock_guard<std::mutex> lock(g_loadedMutex);
        for (void* existing : g_customTxdDictionaries)
            if (existing == dictionary)
                return;
        g_customTxdDictionaries.push_back(dictionary);
    }

    void RemoveTextureDictionary(void* dictionary)
    {
        std::lock_guard<std::mutex> lock(g_loadedMutex);
        for (auto it = g_customTxdDictionaries.begin();
             it != g_customTxdDictionaries.end(); ++it)
        {
            if (*it == dictionary)
            {
                g_customTxdDictionaries.erase(it);
                return;
            }
        }
    }

    // Converted ped DFFs (Unity/IV-style rigs) arrive authored Y-up with the
    // origin at the pelvis. GTA SA renders peds Z-up with the origin at the
    // feet. Frames cannot carry this fix: CClumpModelInfo::SetClump binds the
    // animation hierarchy before this loader runs, the animation system
    // rewrites every skeleton matrix each tick, and CEntity::UpdateRW owns the
    // clump frame. The only data the skin pipeline consumes untouched every
    // frame is the bind geometry, so stand the mesh up in place: rotate the
    // positions by +90 degrees around X (+Y up -> +Z up) and lift the pelvis
    // so the soles land on the origin. Normals rotate with the positions.
    struct PedMorphTargetLayout
    {
        void* parentGeometry;          // 0x00
        float boundingSphereCenter[3]; // 0x08
        float boundingSphereRadius;    // 0x14
        RwV3d* vertices;               // 0x18
        RwV3d* normals;                // 0x20
    };
    static_assert(offsetof(PedMorphTargetLayout, vertices) == (VER_x32 ? 0x14 : 0x18));
    static_assert(offsetof(PedMorphTargetLayout, normals) == (VER_x32 ? 0x18 : 0x20));

    std::mutex g_bakeMutex;
    std::vector<void*> g_bakedGeometries;

    void* BakeStandingAtomic(void* atomicPointer, void*)
    {
        auto atomic = static_cast<RpAtomic*>(atomicPointer);
        RpGeometry* geometry = atomic ? atomic->geometry : nullptr;
        auto targets = geometry && geometry->morphTarget
            ? reinterpret_cast<PedMorphTargetLayout*>(geometry->morphTarget)
            : nullptr;
        FLog("[VoltsModels] atomic %p geom %p verts=%d morphs=%d flags=0x%x mtarget=%p vptr=%p vb=%p mesh=%p",
             atomicPointer, static_cast<void*>(geometry),
             geometry ? geometry->numVertices : 0,
             geometry ? geometry->numMorphTargets : 0,
             geometry ? static_cast<unsigned>(geometry->flags) : 0u,
             geometry ? static_cast<void*>(geometry->morphTarget) : nullptr,
             targets ? static_cast<void*>(targets->vertices) : nullptr,
             geometry ? reinterpret_cast<void*>(geometry->vertexBuffer) : nullptr,
             geometry ? static_cast<void*>(geometry->mesh) : nullptr);
        if (!geometry || !targets || geometry->numVertices <= 0 ||
            targets->vertices == nullptr || geometry->numMorphTargets <= 0)
            return atomicPointer;

        {
            std::lock_guard<std::mutex> lock(g_bakeMutex);
            for (void* baked : g_bakedGeometries)
                if (baked == geometry)
                    return atomicPointer;
            g_bakedGeometries.push_back(geometry);
        }

        // Decide by the bind pose itself: a Y-up source is taller along Y
        // than deep along Z; a GTA-authored ped is the other way around.
        // This keeps already-correct custom skins untouched.
        const RwV3d* sourceVertices = targets->vertices;
        float minY = sourceVertices[0].y;
        float maxY = minY;
        float minZ = sourceVertices[0].z;
        float maxZ = minZ;
        for (int32_t vertex = 1; vertex < geometry->numVertices; ++vertex)
        {
            const RwV3d& position = sourceVertices[vertex];
            if (position.y < minY) minY = position.y;
            if (position.y > maxY) maxY = position.y;
            if (position.z < minZ) minZ = position.z;
            if (position.z > maxZ) maxZ = position.z;
        }
        if ((maxY - minY) <= (maxZ - minZ))
        {
            FLog("[VoltsModels] skin geometry already Z-up (y=%.2f z=%.2f), left as is",
                 maxY - minY, maxZ - minZ);
            return atomicPointer;
        }

        // Source space: +Y up, -Z front, origin wherever the converter left
        // it. Target: +Z up, +Y front (ped forward), origin at the soles.
        // Row-vector convention: (x, y, z) -> (x, -z, y), then lift by the
        // lowest source Y so the feet land on the entity origin.
        const float standLift = -minY;
        for (int32_t target = 0; target < geometry->numMorphTargets; ++target)
        {
            PedMorphTargetLayout& morph = targets[target];
            if (morph.vertices == nullptr)
                continue;
            for (int32_t vertex = 0; vertex < geometry->numVertices; ++vertex)
            {
                const RwV3d position = morph.vertices[vertex];
                morph.vertices[vertex] = RwV3d{
                    position.x, -position.z, position.y + standLift};
                if (morph.normals != nullptr)
                {
                    const RwV3d normal = morph.normals[vertex];
                    morph.normals[vertex] = RwV3d{normal.x, -normal.z, normal.y};
                }
            }
        }

        // The geometry now stands; its cached bounds still describe the old
        // lying pose and would cull the ped at the wrong spot.
        auto calcSphere = reinterpret_cast<RpMorphTargetCalcBoundingSphereFn>(
            g_customModelRwApi.morphTargetCalcBoundingSphere);
        if (calcSphere)
        {
            RwSphere sphere{};
            calcSphere(geometry->morphTarget, &sphere);
            atomic->boundingSphere = sphere;
            atomic->worldBoundingSphere = sphere;
        }

        FLog("[VoltsModels] baked standing pose, %d verts, %d morphs, y=%.2f z=%.2f lift=%.2f, %zu geometries",
             geometry->numVertices, geometry->numMorphTargets,
             maxY - minY, maxZ - minZ, standLift, g_bakedGeometries.size());
        return atomicPointer;
    }

    void NormalizePedClumpOrientation(void* clump, int32_t customId)
    {
        auto forAllAtomics = reinterpret_cast<RpClumpForAllAtomicsFn>(
            g_customModelRwApi.clumpForAllAtomics);
        if (!forAllAtomics)
        {
            FLog("[VoltsModels] atomic iterator unavailable, skin %d keeps DFF pose",
                 customId);
            return;
        }
        if (!clump)
        {
            FLog("[VoltsModels] skin %d has no clump", customId);
            return;
        }

        forAllAtomics(clump, BakeStandingAtomic, nullptr);
        FLog("[VoltsModels] geometry orientation pass done for skin %d", customId);
    }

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
        // Keep the base ped's TXD slot. The custom TXD has no mobile texture
        // database (.idx), so pointing m_nTxdIndex at a fresh slot would make
        // CTxdStore::SetCurrentTxd register a null database. Textures are
        // supplied by the installed RenderWare read callback instead.
        pedInfo->m_nTxdIndex = baseInfo->m_nTxdIndex;
        char txdName[20]{};
        std::snprintf(txdName, sizeof(txdName), "vskin_%d", customId);
        pedInfo->SetModelName(txdName);
        std::snprintf(pedInfo->m_modelName, sizeof(pedInfo->m_modelName),
                      "vskin_%d", customId);

        pedInfo->CClumpModelInfo__SetClump(reinterpret_cast<RpClump*>(loaded.clump));

        if (pedInfo->m_pRwClump != reinterpret_cast<RwClump*>(loaded.clump))
        {
            FLog("[VoltsModels] GTA did not attach DFF clump for skin %d", customId);
            return false;
        }

        NormalizePedClumpOrientation(loaded.clump, customId);

        // AddPedModel already registered this pointer in ms_modelInfoPtrs.
        g_customToInternal.emplace(customId, internalId);
        loaded.internalModelId = internalId;
        loaded.txdSlot = -1;
        FLog("[VoltsModels] registered custom skin %d -> GTA slot %d (base=%d)",
             customId, internalId, info.baseId);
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

            InstallTextureReadCallback();

            if (!LoadStreamAsset(txdPath, txdReader, true,
                                 loaded.txdDictionary, "TXD", modelId))
            {
                PostponeRetry(modelId);
                continue;
            }

            // Register the dictionary before the DFF parse so material
            // texture names resolve through CustomTextureRead.
            AddTextureDictionary(loaded.txdDictionary);

            if (!LoadStreamAsset(dffPath, clumpReader, false,
                                 loaded.clump, "DFF", modelId))
            {
                RemoveTextureDictionary(loaded.txdDictionary);
                PostponeRetry(modelId);
                continue;
            }
            loaded.txdPath = txdPath;
            loaded.dffPath = dffPath;
        }

        if (!RegisterSkinModel(modelId, info, loaded))
        {
            if (!alreadyParsed)
                RemoveTextureDictionary(loaded.txdDictionary);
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
