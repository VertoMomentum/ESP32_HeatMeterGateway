#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

class UpdateCheckHelper
{
public:
    static constexpr uint32_t kAutoCheckIntervalSeconds = 86400;
    static constexpr size_t kMaxResponseBytes = 65536;

    struct ReleaseInfo
    {
        std::string m_version;
        std::string m_downloadUrl;
        std::string m_releaseUrl;
        std::string m_releaseTitle;
    };

    static bool shouldTriggerAutoUpdateCheck(
        bool isAutoCheckEnabled,
        bool isWifiConnected,
        bool isMqttConnected,
        bool hasCheckedUpdates,
        uint32_t nowSeconds,
        uint32_t lastUpdateCheckSeconds);

    static std::string buildReleasesApiUrl(
        const std::string &githubRepo,
        bool includePrerelease,
        bool includeNightly);

    static bool parseReleasesJson(
        const std::string &jsonPayload,
        const std::string &targetBinName,
        bool includePrerelease,
        bool includeNightly,
        ReleaseInfo &outRelease);
};
