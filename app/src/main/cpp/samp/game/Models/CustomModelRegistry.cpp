#include "CustomModelRegistry.h"

std::unordered_map<int32_t, tCustomModelInfo> CCustomModelRegistry::ms_models;
std::unordered_map<uint64_t, bool> CCustomModelRegistry::ms_readyFiles;
uint32_t CCustomModelRegistry::ms_expectedModelCount = 0;
bool CCustomModelRegistry::ms_finishSent = false;
bool CCustomModelRegistry::ms_downloadCompleted = false;
std::mutex CCustomModelRegistry::ms_mutex;

namespace
{
    uint64_t CustomModelFileKey(uint32_t checksum, uint8_t fileType)
    {
        return (static_cast<uint64_t>(checksum) << 8) | fileType;
    }
}

bool CCustomModelRegistry::Store(const tCustomModelInfo& info)
{
    if (info.modelCount == 0 || info.modelCount > MAX_MODEL_COUNT)
        return false;

    if (info.type == 1) {
        if (info.newId < MIN_CUSTOM_SKIN_ID || info.newId > MAX_CUSTOM_SKIN_ID)
            return false;
    } else if (info.type == 2) {
        if (info.newId < MIN_CUSTOM_OBJECT_ID || info.newId > MAX_CUSTOM_OBJECT_ID)
            return false;
    } else {
        return false;
    }

    if (info.baseId < 0 || info.baseId > 20000)
        return false;

    if (info.dffSize == 0 || info.txdSize == 0 ||
        info.dffSize > MAX_MODEL_FILE_SIZE || info.txdSize > MAX_MODEL_FILE_SIZE)
        return false;

    std::lock_guard<std::mutex> lock(ms_mutex);
    if (ms_expectedModelCount != 0 && ms_expectedModelCount != info.modelCount)
        return false;

    ms_expectedModelCount = info.modelCount;
    ms_models[info.newId] = info;
    ms_readyFiles.emplace(CustomModelFileKey(info.dffChecksum, 1), false);
    ms_readyFiles.emplace(CustomModelFileKey(info.txdChecksum, 2), false);
    return true;
}

const tCustomModelInfo* CCustomModelRegistry::Find(int32_t modelId)
{
    std::lock_guard<std::mutex> lock(ms_mutex);
    const auto it = ms_models.find(modelId);
    return it == ms_models.end() ? nullptr : &it->second;
}

bool CCustomModelRegistry::GetFileSizeForChecksum(uint32_t checksum, uint8_t fileType, uint32_t& size)
{
    std::lock_guard<std::mutex> lock(ms_mutex);
    for (const auto& entry : ms_models) {
        const tCustomModelInfo& info = entry.second;
        if (fileType == 1 && info.dffChecksum == checksum) {
            size = info.dffSize;
            return true;
        }
        if (fileType == 2 && info.txdChecksum == checksum) {
            size = info.txdSize;
            return true;
        }
    }
    return false;
}

bool CCustomModelRegistry::MarkFileReady(uint32_t checksum, uint8_t fileType)
{
    std::lock_guard<std::mutex> lock(ms_mutex);
    const auto it = ms_readyFiles.find(CustomModelFileKey(checksum, fileType));
    if (it == ms_readyFiles.end())
        return false;
    it->second = true;
    return true;
}

bool CCustomModelRegistry::TryMarkFinishSent()
{
    std::lock_guard<std::mutex> lock(ms_mutex);
    if (ms_finishSent || ms_expectedModelCount == 0 ||
        ms_models.size() < ms_expectedModelCount || ms_readyFiles.empty())
        return false;

    for (const auto& file : ms_readyFiles) {
        if (!file.second)
            return false;
    }

    ms_finishSent = true;
    return true;
}

void CCustomModelRegistry::MarkDownloadCompleted()
{
    std::lock_guard<std::mutex> lock(ms_mutex);
    ms_downloadCompleted = true;
}

bool CCustomModelRegistry::IsDownloadCompleted()
{
    std::lock_guard<std::mutex> lock(ms_mutex);
    return ms_downloadCompleted;
}

void CCustomModelRegistry::Clear()
{
    std::lock_guard<std::mutex> lock(ms_mutex);
    ms_models.clear();
    ms_readyFiles.clear();
    ms_expectedModelCount = 0;
    ms_finishSent = false;
    ms_downloadCompleted = false;
}

size_t CCustomModelRegistry::Count()
{
    std::lock_guard<std::mutex> lock(ms_mutex);
    return ms_models.size();
}
