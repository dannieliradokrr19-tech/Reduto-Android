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
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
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

    // Converted ped DFFs arrive in the exporter's bind space: Y-up rigs,
    // odd origin, sometimes odd scale. GTA SA renders peds Z-up with the
    // origin at the soles, and the animation system rewrites every skeleton
    // matrix each tick, so frames cannot hold a fix. The only data the skin
    // pipeline consumes untouched every frame is the bind geometry, so the
    // correction is baked into the vertices and normals here.
    //
    // The exact correction depends on the exporter, so it is driven by a
    // small text file that is re-read on every registration:
    //
    //   rx=0 ry=-90 rz=0 yaw=0 scale=1 lift=auto axis=z
    //
    // Angles are degrees, lift is "auto" (lowest point to z=0) or a number
    // added to the chosen axis, mode=off disables the pass. Editing the file
    // and asking the server for the skin again retunes the model without a
    // rebuild.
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

    struct SkinTransformConfig
    {
        // Runtime bind bbox of the source mesh is X=1.83 (head to feet),
        // Y=0.47 (front to back), Z=1.19 (shoulder to shoulder): the body
        // lies along X. Ry(-90) carries X onto the world Z axis and leaves
        // Y as the front/back axis. The rig origin sits at the pelvis and
        // the game already places a ped's origin about one metre above the
        // ground, so the mesh must keep its original pelvis offset: lifting
        // the soles to z=0 makes the ped hover. Flip rx to 180 if the model
        // faces backwards; the height axis stays vertical either way.
        float rx{0.0f};
        float ry{-90.0f};
        float rz{0.0f};
        float yaw{0.0f};
        float scale{1.0f};
        float lift{0.0f};
        bool autoLift{false};
        char axis{'z'};
        bool enabled{true};
        bool debug{false};
        std::string signature{"default"};
        std::string source{"defaults"};
    };

    struct MorphSnapshot
    {
        PedMorphTargetLayout* target{};
        std::vector<RwV3d> vertices;
        std::vector<RwV3d> normals;
    };

    struct GeometryBakeState
    {
        std::string signature;
        void* morphTargets{};
        std::vector<MorphSnapshot> morphs;
    };

    std::mutex g_bakeMutex;
    std::unordered_map<void*, GeometryBakeState> g_bakedGeometries;

    void RebuildTransformSignature(SkinTransformConfig& config)
    {
        char buffer[160];
        char lift[24];
        if (config.autoLift)
            snprintf(lift, sizeof(lift), "auto");
        else
            snprintf(lift, sizeof(lift), "%.3f", config.lift);
        snprintf(buffer, sizeof(buffer),
                 "rx=%.2f ry=%.2f rz=%.2f yaw=%.2f scale=%.4f axis=%c lift=%s debug=%d",
                 config.rx, config.ry, config.rz, config.yaw, config.scale, config.axis,
                 lift, config.debug ? 1 : 0);
        config.signature = buffer;
    }

    void ParseTransformConfig(const std::string& text, SkinTransformConfig& config)
    {
        std::istringstream lines(text);
        std::string line;
        while (std::getline(lines, line))
        {
            const auto comment = line.find('#');
            if (comment != std::string::npos)
                line.erase(comment);
            for (char& character : line)
                if (character == ',' || character == '\t')
                    character = ' ';

            std::istringstream tokens(line);
            std::string token;
            while (tokens >> token)
            {
                const auto separator = token.find('=');
                const std::string key = separator == std::string::npos
                    ? token : token.substr(0, separator);
                const std::string value = separator == std::string::npos
                    ? std::string{} : token.substr(separator + 1);

                if (key == "rx")
                    config.rx = strtof(value.c_str(), nullptr);
                else if (key == "ry")
                    config.ry = strtof(value.c_str(), nullptr);
                else if (key == "rz")
                    config.rz = strtof(value.c_str(), nullptr);
                else if (key == "yaw")
                    config.yaw = strtof(value.c_str(), nullptr);
                else if (key == "scale")
                {
                    const float scale = strtof(value.c_str(), nullptr);
                    config.scale = scale > 0.0f ? scale : 1.0f;
                }
                else if (key == "lift")
                {
                    if (value == "auto")
                        config.autoLift = true;
                    else
                    {
                        config.autoLift = false;
                        config.lift = strtof(value.c_str(), nullptr);
                    }
                }
                else if (key == "axis" && !value.empty())
                {
                    const char axis = static_cast<char>(tolower(value[0]));
                    if (axis == 'x' || axis == 'y' || axis == 'z')
                        config.axis = axis;
                }
                else if (key == "mode")
                    config.enabled = value != "off" && value != "0" && value != "false";
                else if (key == "debug")
                    config.debug = value == "1" || value == "on" || value == "true";
            }
        }
    }

    SkinTransformConfig LoadTransformConfig()
    {
        static const char* candidates[] = {
            "/sdcard/Download/volts_skin.txt",
            "/storage/emulated/0/Download/volts_skin.txt",
            "/sdcard/Android/data/com.nexion.online/files/volts_skin.txt",
            "volts_skin.txt",
        };

        SkinTransformConfig config;
        for (const char* path : candidates)
        {
            std::ifstream file(path);
            if (!file.good())
                continue;
            std::stringstream buffer;
            buffer << file.rdbuf();
            ParseTransformConfig(buffer.str(), config);
            config.source = path;
            break;
        }
        RebuildTransformSignature(config);
        return config;
    }

    struct SkinRotator
    {
        float cx, sx, cy, sy, cz, sz, cw, sw;

        explicit SkinRotator(const SkinTransformConfig& config)
        {
            constexpr float degToRad = 3.14159265358979323846f / 180.0f;
            cx = cosf(config.rx * degToRad); sx = sinf(config.rx * degToRad);
            cy = cosf(config.ry * degToRad); sy = sinf(config.ry * degToRad);
            cz = cosf(config.rz * degToRad); sz = sinf(config.rz * degToRad);
            cw = cosf(config.yaw * degToRad); sw = sinf(config.yaw * degToRad);
        }

        // Column-vector convention: X, then Y, then Z, then the facing yaw.
        RwV3d Apply(const RwV3d& v) const
        {
            const float y1 = v.y * cx - v.z * sx;
            const float z1 = v.y * sx + v.z * cx;
            const float x1 = v.x;

            const float x2 = x1 * cy + z1 * sy;
            const float z2 = -x1 * sy + z1 * cy;
            const float y2 = y1;

            const float x3 = x2 * cz - y2 * sz;
            const float y3 = x2 * sz + y2 * cz;
            const float z3 = z2;

            // After the bake the height axis is Z, so the facing spin is
            // about the world up axis.
            return RwV3d{x3 * cw - y3 * sw, x3 * sw + y3 * cw, z3};
        }
    };

    void SnapshotMorphs(RpGeometry* geometry, PedMorphTargetLayout* targets,
                        std::vector<MorphSnapshot>& snapshots)
    {
        snapshots.resize(geometry->numMorphTargets);
        for (int32_t morph = 0; morph < geometry->numMorphTargets; ++morph)
        {
            PedMorphTargetLayout& target = targets[morph];
            MorphSnapshot& snapshot = snapshots[morph];
            snapshot.target = &target;
            if (target.vertices)
                snapshot.vertices.assign(target.vertices, target.vertices + geometry->numVertices);
            if (target.normals)
                snapshot.normals.assign(target.normals, target.normals + geometry->numVertices);
        }
    }

    void RestoreMorphs(std::vector<MorphSnapshot>& snapshots)
    {
        for (MorphSnapshot& snapshot : snapshots)
        {
            if (snapshot.target && snapshot.target->vertices && !snapshot.vertices.empty())
                memcpy(snapshot.target->vertices, snapshot.vertices.data(),
                       snapshot.vertices.size() * sizeof(RwV3d));
            if (snapshot.target && snapshot.target->normals && !snapshot.normals.empty())
                memcpy(snapshot.target->normals, snapshot.normals.data(),
                       snapshot.normals.size() * sizeof(RwV3d));
        }
    }

    void BoundingBox(const RwV3d* vertices, int32_t count, float bounds[6])
    {
        bounds[0] = bounds[1] = bounds[2] = 1.0e30f;
        bounds[3] = bounds[4] = bounds[5] = -1.0e30f;
        for (int32_t vertex = 0; vertex < count; ++vertex)
        {
            const RwV3d& position = vertices[vertex];
            if (position.x < bounds[0]) bounds[0] = position.x;
            if (position.y < bounds[1]) bounds[1] = position.y;
            if (position.z < bounds[2]) bounds[2] = position.z;
            if (position.x > bounds[3]) bounds[3] = position.x;
            if (position.y > bounds[4]) bounds[4] = position.y;
            if (position.z > bounds[5]) bounds[5] = position.z;
        }
    }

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

        // A skinned geometry must stay in its authored bind pose. The skin's
        // inverse bind matrices already carry the source orientation, and the
        // render pipeline applies them to every vertex. Rotating the vertices
        // here would rotate the mesh a second time once a bone moves.
        if (geometry && RpSkinGeometryGetSkin(geometry) != nullptr)
        {
            FLog("[VoltsModels] geometry %p is skinned, keeping authored bind vertices",
                 static_cast<void*>(geometry));
            return atomicPointer;
        }

        if (!geometry || !targets || geometry->numVertices <= 0 ||
            targets->vertices == nullptr || geometry->numMorphTargets <= 0)
            return atomicPointer;

        const SkinTransformConfig config = LoadTransformConfig();
        FLog("[VoltsModels] transform %s (source=%s)",
             config.signature.c_str(), config.source.c_str());

        if (!config.enabled)
        {
            FLog("[VoltsModels] transform disabled, geometry left as authored");
            return atomicPointer;
        }
        if ((geometry->flags & rpGEOMETRYNATIVE) != 0)
        {
            FLog("[VoltsModels] geometry 0x%p flags=0x%x is native, vertices are not editable here",
                 static_cast<void*>(geometry), static_cast<unsigned>(geometry->flags));
            return atomicPointer;
        }

        std::lock_guard<std::mutex> lock(g_bakeMutex);
        GeometryBakeState& state = g_bakedGeometries[geometry];
        // A recycled geometry address must not inherit the old snapshot.
        if (state.morphTargets != targets)
        {
            state.morphs.clear();
            state.signature.clear();
            state.morphTargets = targets;
        }
        if (state.signature == config.signature && !state.morphs.empty())
            return atomicPointer;

        if (state.morphs.empty())
            SnapshotMorphs(geometry, targets, state.morphs);
        else
            RestoreMorphs(state.morphs);

        float before[6];
        if (!state.morphs.empty() && !state.morphs[0].vertices.empty())
            BoundingBox(state.morphs[0].vertices.data(), geometry->numVertices, before);
        else
            memset(before, 0, sizeof(before));

        const SkinRotator rotator(config);
        for (MorphSnapshot& snapshot : state.morphs)
        {
            if (!snapshot.target->vertices)
                continue;
            for (int32_t vertex = 0; vertex < geometry->numVertices; ++vertex)
            {
                RwV3d& position = snapshot.target->vertices[vertex];
                position = rotator.Apply(position);
                position.x *= config.scale;
                position.y *= config.scale;
                position.z *= config.scale;
            }
        }

        float axisMin = 1.0e30f;
        for (const MorphSnapshot& snapshot : state.morphs)
            if (snapshot.target->vertices)
                for (int32_t vertex = 0; vertex < geometry->numVertices; ++vertex)
                {
                    const RwV3d& position = snapshot.target->vertices[vertex];
                    const float value = config.axis == 'x' ? position.x
                        : config.axis == 'z' ? position.z : position.y;
                    if (value < axisMin) axisMin = value;
                }
        const float lift = config.autoLift
            ? (std::isfinite(axisMin) ? -axisMin : 0.0f) : config.lift;

        for (MorphSnapshot& snapshot : state.morphs)
        {
            if (!snapshot.target->vertices)
                continue;
            for (int32_t vertex = 0; vertex < geometry->numVertices; ++vertex)
            {
                if (config.axis == 'x')
                    snapshot.target->vertices[vertex].x += lift;
                else if (config.axis == 'z')
                    snapshot.target->vertices[vertex].z += lift;
                else
                    snapshot.target->vertices[vertex].y += lift;
                if (snapshot.target->normals)
                {
                    RwV3d normal = rotator.Apply(snapshot.target->normals[vertex]);
                    const float length = sqrtf(normal.x * normal.x + normal.y * normal.y +
                                               normal.z * normal.z);
                    if (length > 1.0e-6f)
                        snapshot.target->normals[vertex] =
                            RwV3d{normal.x / length, normal.y / length, normal.z / length};
                }
            }
        }

        float after[6];
        BoundingBox(targets->vertices, geometry->numVertices, after);

        auto calcSphere = reinterpret_cast<RpMorphTargetCalcBoundingSphereFn>(
            g_customModelRwApi.morphTargetCalcBoundingSphere);
        if (calcSphere)
        {
            RwSphere sphere{};
            calcSphere(geometry->morphTarget, &sphere);
            atomic->boundingSphere = sphere;
            atomic->worldBoundingSphere = sphere;
        }

        FLog("[VoltsModels] baked geometry %p: before x=[%.2f..%.2f] y=[%.2f..%.2f] z=[%.2f..%.2f]",
             static_cast<void*>(geometry), before[0], before[3], before[1], before[4],
             before[2], before[5]);
        FLog("[VoltsModels] baked geometry %p: after  x=[%.2f..%.2f] y=[%.2f..%.2f] z=[%.2f..%.2f] lift=%.3f morphs=%zu",
             static_cast<void*>(geometry), after[0], after[3], after[1], after[4],
             after[2], after[5], lift, state.morphs.size());

        if (config.debug)
        {
            char sample[256];
            int written = 0;
            const int32_t limit = geometry->numVertices < 6 ? geometry->numVertices : 6;
            for (int32_t vertex = 0; vertex < limit; ++vertex)
            {
                const RwV3d& position = targets->vertices[vertex];
                written += snprintf(sample + written, sizeof(sample) - written,
                                    " (%.3f,%.3f,%.3f)", position.x, position.y, position.z);
                if (written < 0 || written >= static_cast<int>(sizeof(sample)))
                    break;
            }
            FLog("[VoltsModels] vertex sample:%s", sample);
        }

        state.signature = config.signature;
        return atomicPointer;
    }

    using RwFrameGetNameFn = const char* (*)(RwFrame*);
    using RwFrameSetNameFn = void (*)(RwFrame*, const char*);

    bool NameEqualsIgnoreCase(const char* left, const char* right)
    {
        if (!left || !right)
            return false;
        while (*left && *right)
        {
            if (tolower(static_cast<unsigned char>(*left)) !=
                tolower(static_cast<unsigned char>(*right)))
                return false;
            ++left;
            ++right;
        }
        return *left == *right;
    }

    // The DFF was exported with the engine's own bone list but several names
    // kept a leading space or a truncated suffix. SetClump binds the ped
    // animation hierarchy by name, so the frames must match the names that
    // ConvertBoneTag2BoneName returns exactly.
    const char* CanonicalBoneName(const char* name)
    {
        while (name && *name == ' ')
            ++name;
        struct Alias { const char* from; const char* to; };
        static const Alias aliases[] = {
            {"Root", "Root"},
            {"Pelvis", "Pelvis"},
            {"Spine", "Spine"},
            {"Spine1", "Spine1"},
            {"Neck", "Neck"},
            {"Head", "Head"},
            {"Jaw", "Jaw"},
            {"L Brow", "L Brow"},
            {"R Brow", "R Brow"},
            {"Bip01 L Clavicle", "Bip01 L Clavicle"},
            {"L UpperArm", "L UpperArm"},
            {"L ForeArm", "L Forearm"},
            {"L Hand", "L Hand"},
            {"L Finger", "L Fingers"},
            {"L Finger01", "L Finger01"},
            {"Bip01 R Clavicle", "Bip01 R Clavicle"},
            {"R UpperArm", "R UpperArm"},
            {"R ForeArm", "R Forearm"},
            {"R Hand", "R Hand"},
            {"R Finger", "R Fingers"},
            {"R Finger01", "R Finger01"},
            {"L breast", "L Breast"},
            {"R breast", "R Breast"},
            {"Belly", "Belly"},
            {"L Thigh", "L Thigh"},
            {"L Calf", "L Calf"},
            {"L Foot", "L Foot"},
            {"L Toe0", "L Toe"},
            {"R Thigh", "R Thigh"},
            {"R Calf", "R Calf"},
            {"R Foot", "R Foot"},
            {"R Toe0", "R Toe"},
        };
        for (const Alias& alias : aliases)
            if (NameEqualsIgnoreCase(name, alias.from))
                return alias.to;
        return nullptr;
    }

    void RenameFrameTree(RwFrame* frame, RwFrameGetNameFn getName,
                         RwFrameSetNameFn setName, int& renamed)
    {
        if (!frame)
            return;
        const char* current = getName ? getName(frame) : nullptr;
        const char* canonical = CanonicalBoneName(current);
        if (canonical && !NameEqualsIgnoreCase(current, canonical))
        {
            setName(frame, canonical);
            ++renamed;
            FLog("[VoltsModels] bone rename: '%s' -> '%s'", current, canonical);
        }
        for (RwFrame* child = frame->child; child; child = child->next)
            RenameFrameTree(child, getName, setName, renamed);
    }

    void NormalizeSkeletonNames(void* clump, int32_t customId)
    {
        auto getName = reinterpret_cast<RwFrameGetNameFn>(g_customModelRwApi.frameGetName);
        auto setName = reinterpret_cast<RwFrameSetNameFn>(g_customModelRwApi.frameSetName);
        if (!getName || !setName)
        {
            FLog("[VoltsModels] frame name API unavailable, skin %d keeps DFF bone names",
                 customId);
            return;
        }
        auto rwClump = reinterpret_cast<RpClump*>(clump);
        auto root = reinterpret_cast<RwFrame*>(RpClumpGetFrame(rwClump));
        if (!root)
        {
            FLog("[VoltsModels] skin %d has no frame root for renaming", customId);
            return;
        }
        int renamed = 0;
        RenameFrameTree(root, getName, setName, renamed);
        FLog("[VoltsModels] skeleton names normalized for skin %d: %d renamed",
             customId, renamed);
    }

    struct SkinPipelineAudit
    {
        int32_t atomics{};
        int32_t skinned{};
        int32_t staticGeometry{};
    };

    // RpClumpGtaStreamRead builds atomics by hand and never runs the atomic
    // plugin stream callbacks, so the skin plugin's "always" callback that
    // normally attaches the skinned pipeline is skipped. Without it the skin
    // data and animation hierarchy exist, but the atomic keeps the default
    // pipeline and renders its bind vertices as static geometry.
    void* AttachSkinPipeline(void* atomicPointer, void* data)
    {
        auto* audit = static_cast<SkinPipelineAudit*>(data);
        auto* atomic = static_cast<RpAtomic*>(atomicPointer);
        if (!atomic)
            return atomicPointer;
        ++audit->atomics;

        RpGeometry* geometry = atomic->geometry;
        RpSkin* skin = geometry ? RpSkinGeometryGetSkin(geometry) : nullptr;
        if (!skin)
        {
            ++audit->staticGeometry;
            FLog("[VoltsModels] atomic %p has no skin, static geometry", atomic);
            return atomicPointer;
        }

        ++audit->skinned;
        RpSkinAtomicSetType(atomic, rpSKINTYPEGENERIC);
        FLog("[VoltsModels] skinned atomic %p skin=%p bones=%d type=%d hierarchy=%p",
             atomic, static_cast<void*>(skin), RpSkinGetNumBones(skin),
             static_cast<int>(RpSkinAtomicGetType(atomic)),
             static_cast<void*>(RpSkinAtomicGetHAnimHierarchy(atomic)));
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

        NormalizeSkeletonNames(loaded.clump, customId);

        // The base ped carries the engine's clump flags. bHasComplexHierarchy
        // makes CreateInstance skip wiring the cloned HAnim hierarchy and lets
        // the clone keep the source atomic's hierarchy pointer, which no
        // per-ped animation ever updates. A custom ped has one atomic, so the
        // standard root-hierarchy path is the correct one.
        const uint16_t inheritedFlags = pedInfo->m_nFlags;
        pedInfo->m_nFlags &= static_cast<uint16_t>(~0x0200u);
        FLog("[VoltsModels] skin %d model flags 0x%04x (animBlend=%d complexHierarchy=%d) -> 0x%04x",
             customId, inheritedFlags,
             (inheritedFlags & 0x0100) ? 1 : 0,
             (inheritedFlags & 0x0200) ? 1 : 0,
             pedInfo->m_nFlags);

        SkinPipelineAudit skinAudit;
        if (auto forAllAtomics = reinterpret_cast<RpClumpForAllAtomicsFn>(
                g_customModelRwApi.clumpForAllAtomics))
            forAllAtomics(loaded.clump, AttachSkinPipeline, &skinAudit);
        FLog("[VoltsModels] skin %d pipeline pass: atomics=%d skinned=%d static=%d",
             customId, skinAudit.atomics, skinAudit.skinned, skinAudit.staticGeometry);

        pedInfo->CClumpModelInfo__SetClump(reinterpret_cast<RpClump*>(loaded.clump));

        if (pedInfo->m_pRwClump != reinterpret_cast<RwClump*>(loaded.clump))
        {
            FLog("[VoltsModels] GTA did not attach DFF clump for skin %d", customId);
            return false;
        }

        if (RpHAnimHierarchy* hierarchy =
                GetAnimHierarchyFromClump(reinterpret_cast<RpClump*>(loaded.clump)))
            FLog("[VoltsModels] skin %d hierarchy=%p nodes=%d flags=0x%x",
                 customId, static_cast<void*>(hierarchy), hierarchy->numNodes,
                 hierarchy->flags);
        else
            FLog("[VoltsModels] skin %d has no animation hierarchy", customId);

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
