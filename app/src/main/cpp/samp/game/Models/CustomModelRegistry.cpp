#include "CustomModelRegistry.h"

std::unordered_map<int32_t, tCustomModelInfo> CCustomModelRegistry::ms_models;
std::unordered_map<uint64_t, bool> CCustomModelRegistry::ms_readyFiles;
std::unordered_map<uint64_t, std::string> CCustomModelRegistry::ms_filePaths;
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

bool CCustomModelRegistry::MarkFileReady(uint32_t checksum, uint8_t fileType, const std::string& path)
{
    if (path.empty())
        return false;

    std::lock_guard<std::mutex> lock(ms_mutex);
    const uint64_t key = CustomModelFileKey(checksum, fileType);
    const auto it = ms_readyFiles.find(key);
    if (it == ms_readyFiles.end())
        return false;

    ms_filePaths[key] = path;
    it->second = true;
    return true;
}

bool CCustomModelRegistry::GetReadyFilePath(uint32_t checksum, uint8_t fileType, std::string& path)
{
    std::lock_guard<std::mutex> lock(ms_mutex);
    const uint64_t key = CustomModelFileKey(checksum, fileType);
    const auto ready = ms_readyFiles.find(key);
    const auto file = ms_filePaths.find(key);
    if (ready == ms_readyFiles.end() || !ready->second || file == ms_filePaths.end())
        return false;

    path = file->second;
    return true;
}

bool CCustomModelRegistry::GetReadyModelFiles(
    int32_t modelId,
    tCustomModelInfo& info,
    std::string& dffPath,
    std::string& txdPath)
{
    std::lock_guard<std::mutex> lock(ms_mutex);

    const auto model = ms_models.find(modelId);
    if (model == ms_models.end())
        return false;

    const tCustomModelInfo& storedInfo = model->second;
    const uint64_t dffKey = CustomModelFileKey(storedInfo.dffChecksum, 1);
    const uint64_t txdKey = CustomModelFileKey(storedInfo.txdChecksum, 2);

    const auto dffReady = ms_readyFiles.find(dffKey);
    const auto txdReady = ms_readyFiles.find(txdKey);
    const auto dffFile = ms_filePaths.find(dffKey);
    const auto txdFile = ms_filePaths.find(txdKey);

    // Return a complete snapshot only after both files have passed Java-side
    // size/CRC verification and their native paths have been registered.
    if (dffReady == ms_readyFiles.end() || !dffReady->second ||
        txdReady == ms_readyFiles.end() || !txdReady->second ||
        dffFile == ms_filePaths.end() || txdFile == ms_filePaths.end() ||
        dffFile->second.empty() || txdFile->second.empty())
        return false;

    info = storedInfo;
    dffPath = dffFile->second;
    txdPath = txdFile->second;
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
    ms_filePaths.clear();
    ms_expectedModelCount = 0;
    ms_finishSent = false;
    ms_downloadCompleted = false;
}

size_t CCustomModelRegistry::Count()
{
    std::lock_guard<std::mutex> lock(ms_mutex);
    return ms_models.size();
}

void CCustomModelRegistry::GetReadySkinIds(std::vector<int32_t>& modelIds)
{
    std::lock_guard<std::mutex> lock(ms_mutex);
    modelIds.clear();
    for (const auto& entry : ms_models) {
        const tCustomModelInfo& info = entry.second;
        if (info.type != 1 ||
            info.newId < MIN_CUSTOM_SKIN_ID ||
            info.newId > MAX_CUSTOM_SKIN_ID)
            continue;

        const auto dffKey = CustomModelFileKey(info.dffChecksum, 1);
        const auto txdKey = CustomModelFileKey(info.txdChecksum, 2);
        const auto dffReady = ms_readyFiles.find(dffKey);
        const auto txdReady = ms_readyFiles.find(txdKey);
        const auto dffPath = ms_filePaths.find(dffKey);
        const auto txdPath = ms_filePaths.find(txdKey);
        if (dffReady != ms_readyFiles.end() && dffReady->second &&
            txdReady != ms_readyFiles.end() && txdReady->second &&
            dffPath != ms_filePaths.end() && !dffPath->second.empty() &&
            txdPath != ms_filePaths.end() && !txdPath->second.empty())
            modelIds.push_back(info.newId);
    }
}
