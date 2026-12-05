#include "PullOtaHelper.h"
#include <cstring>

int PullOtaHelper::calculateProgressPercent(int bytesRead, int totalBytes)
{
    if (totalBytes <= 0 || bytesRead < 0)
    {
        return -1;
    }

    int64_t percent = (static_cast<int64_t>(bytesRead) * 100) / totalBytes;
    if (percent > 100)
    {
        return 100;
    }
    return static_cast<int>(percent);
}

int PullOtaHelper::clampProgressPercent(int percent)
{
    if (percent < 0)
    {
        return 0;
    }
    if (percent > 100)
    {
        return 100;
    }
    return percent;
}

bool PullOtaHelper::shouldLogProgressMilestone(int bytesRead, int totalBytes, int &lastReportedStep)
{
    if (bytesRead <= 0)
    {
        return false;
    }

    if (totalBytes > 0)
    {
        int percent = calculateProgressPercent(bytesRead, totalBytes);
        int milestone = (percent / kProgressStepPercent) * kProgressStepPercent;
        if (milestone > lastReportedStep && milestone > 0)
        {
            lastReportedStep = milestone;
            return true;
        }
        return false;
    }

    int chunkStep = bytesRead / kUnknownSizeStepBytes;
    if (chunkStep > lastReportedStep)
    {
        lastReportedStep = chunkStep;
        return true;
    }
    return false;
}

std::string PullOtaHelper::extractBoundedString(const char *buffer, size_t maxLen)
{
    if (buffer == nullptr || maxLen == 0)
    {
        return "";
    }

    const void *nullPos = std::memchr(buffer, '\0', maxLen);
    size_t length = (nullPos != nullptr)
                        ? static_cast<size_t>(static_cast<const char *>(nullPos) - buffer)
                        : maxLen;
    return std::string(buffer, length);
}

std::string PullOtaHelper::formatStartMessage(const std::string &url, uint32_t freeHeapBytes)
{
    return "[OTA] Starting Pull-OTA (free heap: " + std::to_string(freeHeapBytes) +
           " bytes): " + url + "\r\n";
}

std::string PullOtaHelper::formatImageInfoMessage(const std::string &version, int totalBytes)
{
    if (totalBytes > 0)
    {
        return "[OTA] Target firmware version: " + version +
               " (" + std::to_string(totalBytes) + " bytes)\r\n";
    }
    return "[OTA] Target firmware version: " + version + " (size unknown)\r\n";
}

std::string PullOtaHelper::formatProgressMessage(int bytesRead, int totalBytes)
{
    int percent = calculateProgressPercent(bytesRead, totalBytes);
    if (percent >= 0)
    {
        return "[OTA] Download progress: " + std::to_string(percent) + "% (" +
               std::to_string(bytesRead) + "/" + std::to_string(totalBytes) + " bytes)\r\n";
    }
    return "[OTA] Downloaded " + std::to_string(bytesRead) + " bytes...\r\n";
}

std::string PullOtaHelper::formatStageErrorMessage(const std::string &stage, const std::string &errorName)
{
    return "[OTA] HTTPS OTA failed at stage '" + stage + "': " + errorName + "\r\n";
}
