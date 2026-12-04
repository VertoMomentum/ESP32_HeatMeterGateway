#include "UpdateCheckHelper.h"
#include "cJSON.h"

namespace
{
bool tryExtractRelease(
    const cJSON *releaseObj,
    const std::string &targetBinName,
    bool includePrerelease,
    bool includeNightly,
    UpdateCheckHelper::ReleaseInfo &outRelease)
{
    if (releaseObj == nullptr || !cJSON_IsObject(releaseObj))
    {
        return false;
    }

    const cJSON *draftItem = cJSON_GetObjectItem(releaseObj, "draft");
    if (draftItem != nullptr && cJSON_IsTrue(draftItem))
    {
        return false;
    }

    const cJSON *tagItem = cJSON_GetObjectItem(releaseObj, "tag_name");
    if (!cJSON_IsString(tagItem) || tagItem->valuestring == nullptr || tagItem->valuestring[0] == '\0')
    {
        return false;
    }

    const cJSON *nameItem = cJSON_GetObjectItem(releaseObj, "name");
    const cJSON *preItem = cJSON_GetObjectItem(releaseObj, "prerelease");
    const cJSON *htmlUrlItem = cJSON_GetObjectItem(releaseObj, "html_url");

    std::string tagName = tagItem->valuestring;
    std::string releaseName = (cJSON_IsString(nameItem) && nameItem->valuestring != nullptr && nameItem->valuestring[0] != '\0')
                                  ? nameItem->valuestring
                                  : tagName;
    std::string htmlUrl = (cJSON_IsString(htmlUrlItem) && htmlUrlItem->valuestring != nullptr)
                              ? htmlUrlItem->valuestring
                              : "";
    bool isPrerelease = (preItem != nullptr && cJSON_IsTrue(preItem));

    bool isNightly = (tagName.find("nightly") != std::string::npos ||
                      releaseName.find("nightly") != std::string::npos);
    if (isNightly && !includeNightly)
    {
        return false;
    }
    if (isPrerelease && !isNightly && !includePrerelease)
    {
        return false;
    }

    const cJSON *assets = cJSON_GetObjectItem(releaseObj, "assets");
    if (assets == nullptr || !cJSON_IsArray(assets))
    {
        return false;
    }

    int assetCount = cJSON_GetArraySize(assets);
    for (int j = 0; j < assetCount; j++)
    {
        const cJSON *asset = cJSON_GetArrayItem(assets, j);
        if (asset == nullptr || !cJSON_IsObject(asset))
        {
            continue;
        }

        const cJSON *assetName = cJSON_GetObjectItem(asset, "name");
        const cJSON *assetUrl = cJSON_GetObjectItem(asset, "browser_download_url");

        if (cJSON_IsString(assetName) && assetName->valuestring != nullptr &&
            cJSON_IsString(assetUrl) && assetUrl->valuestring != nullptr &&
            targetBinName == assetName->valuestring)
        {
            outRelease.m_version = tagName;
            outRelease.m_downloadUrl = assetUrl->valuestring;
            outRelease.m_releaseUrl = htmlUrl;
            outRelease.m_releaseTitle = releaseName;
            return true;
        }
    }

    return false;
}
} // namespace

bool UpdateCheckHelper::shouldTriggerAutoUpdateCheck(
    bool isAutoCheckEnabled,
    bool isWifiConnected,
    bool isMqttConnected,
    bool hasCheckedUpdates,
    uint32_t nowSeconds,
    uint32_t lastUpdateCheckSeconds)
{
    if (!isAutoCheckEnabled || !isWifiConnected || !isMqttConnected)
    {
        return false;
    }

    if (!hasCheckedUpdates)
    {
        return true;
    }

    return (nowSeconds - lastUpdateCheckSeconds) >= kAutoCheckIntervalSeconds;
}

std::string UpdateCheckHelper::buildReleasesApiUrl(
    const std::string &githubRepo,
    bool includePrerelease,
    bool includeNightly)
{
    if (githubRepo.empty())
    {
        return "";
    }

    if (!includePrerelease && !includeNightly)
    {
        return "https://api.github.com/repos/" + githubRepo + "/releases/latest";
    }

    return "https://api.github.com/repos/" + githubRepo + "/releases?per_page=3";
}

bool UpdateCheckHelper::parseReleasesJson(
    const std::string &jsonPayload,
    const std::string &targetBinName,
    bool includePrerelease,
    bool includeNightly,
    ReleaseInfo &outRelease)
{
    outRelease = {};

    cJSON *root = cJSON_Parse(jsonPayload.c_str());
    if (root == nullptr)
    {
        return false;
    }

    bool isValidStructure = false;
    if (cJSON_IsObject(root))
    {
        isValidStructure = true;
        tryExtractRelease(root, targetBinName, includePrerelease, includeNightly, outRelease);
    }
    else if (cJSON_IsArray(root))
    {
        isValidStructure = true;
        int releaseCount = cJSON_GetArraySize(root);
        for (int i = 0; i < releaseCount; i++)
        {
            const cJSON *releaseObj = cJSON_GetArrayItem(root, i);
            if (tryExtractRelease(releaseObj, targetBinName, includePrerelease, includeNightly, outRelease))
            {
                break;
            }
        }
    }

    cJSON_Delete(root);
    return isValidStructure;
}
