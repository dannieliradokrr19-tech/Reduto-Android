#include "CustomModelRegistry.h"

std::unordered_map<int32_t, tCustomModelInfo> CCustomModelRegistry::ms_models;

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

    ms_models[info.newId] = info;
    return true;
}

const tCustomModelInfo* CCustomModelRegistry::Find(int32_t modelId)
{
    const auto it = ms_models.find(modelId);
    return it == ms_models.end() ? nullptr : &it->second;
}

bool CCustomModelRegistry::GetFileSizeForChecksum(uint32_t checksum, uint8_t fileType, uint32_t& size)
{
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

void CCustomModelRegistry::Clear()
{
    ms_models.clear();
}

size_t CCustomModelRegistry::Count()
{
    return ms_models.size();
}
