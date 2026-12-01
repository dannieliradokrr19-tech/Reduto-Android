#pragma once

#include <cstdint>
#include <cstddef>
#include <unordered_map>
#include <mutex>
#include <string>
#include <vector>

struct tCustomModelInfo
{
    uint32_t poolId{};
    uint32_t modelCount{};
    uint8_t type{};
    int32_t virtualWorld{};
    int32_t baseId{};
    int32_t newId{};
    uint32_t dffChecksum{};
    uint32_t txdChecksum{};
    uint32_t dffSize{};
    uint32_t txdSize{};
    uint8_t timeOn{};
    uint8_t timeOff{};
};

class CCustomModelRegistry
{
public:
    static constexpr int32_t MIN_CUSTOM_SKIN_ID = 20001;
    static constexpr int32_t MAX_CUSTOM_SKIN_ID = 30000;
    static constexpr int32_t MIN_CUSTOM_OBJECT_ID = -30000;
    static constexpr int32_t MAX_CUSTOM_OBJECT_ID = -1000;
    static constexpr uint32_t MAX_MODEL_COUNT = 10000;
    static constexpr uint32_t MAX_MODEL_FILE_SIZE = 512u * 1024u * 1024u;

    static bool Store(const tCustomModelInfo& info);
    static const tCustomModelInfo* Find(int32_t modelId);
    static bool GetFileSizeForChecksum(uint32_t checksum, uint8_t fileType, uint32_t& size);
    static bool MarkFileReady(uint32_t checksum, uint8_t fileType, const std::string& path);
    static bool GetReadyFilePath(uint32_t checksum, uint8_t fileType, std::string& path);
    static bool GetReadyModelFiles(int32_t modelId, tCustomModelInfo& info,
                                   std::string& dffPath, std::string& txdPath);
    static bool TryMarkFinishSent();
    static void MarkDownloadCompleted();
    static bool IsDownloadCompleted();
    static void Clear();
    static size_t Count();
    static void GetReadySkinIds(std::vector<int32_t>& modelIds);

private:
    static std::unordered_map<int32_t, tCustomModelInfo> ms_models;
    static std::unordered_map<uint64_t, bool> ms_readyFiles;
    static std::unordered_map<uint64_t, std::string> ms_filePaths;
    static uint32_t ms_expectedModelCount;
    static bool ms_finishSent;
    static bool ms_downloadCompleted;
    static std::mutex ms_mutex;
};
