#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

class PullOtaHelper
{
public:
    static constexpr int kHttpRxBufferSize = 4096;
    static constexpr int kHttpTxBufferSize = 4096;
    static constexpr int kHttpTimeoutMs = 30000;
    static constexpr uint32_t kTaskPriority = 4;
    static constexpr uint32_t kChunkYieldDelayMs = 10;
    static constexpr int kProgressStepPercent = 10;
    static constexpr int kUnknownSizeStepBytes = 65536;

    static int calculateProgressPercent(int bytesRead, int totalBytes);

    static int clampProgressPercent(int percent);

    static bool shouldLogProgressMilestone(int bytesRead, int totalBytes, int &lastReportedStep);

    static std::string extractBoundedString(const char *buffer, size_t maxLen);

    static std::string formatStartMessage(const std::string &url, uint32_t freeHeapBytes);

    static std::string formatImageInfoMessage(const std::string &version, int totalBytes);

    static std::string formatProgressMessage(int bytesRead, int totalBytes);

    static std::string formatStageErrorMessage(const std::string &stage, const std::string &errorName);
};
