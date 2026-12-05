#pragma once

#include <cstdint>
#include <map>
#include <string>
#include "ConfigManager.h"

class WebUiHelper
{
public:
    enum class OtaState : int
    {
        Idle = 0,
        Updating,
        Rebooting,
        Failed
    };

    static std::string escapeHtml(const std::string &input);
    static std::string escapeJson(const std::string &input);
    static std::string urlDecode(const std::string &src);
    static void parseFormBody(const std::string &body, std::map<std::string, std::string> &params);
    static std::string getPasswordPlaceholder(const std::string &password);
    static std::string formatBootId(uint32_t randomValue);
    static std::string otaStateToString(OtaState state);
    static std::string buildStatusJson(const std::string &bootId,
                                       OtaState otaState,
                                       const std::string &otaError = "",
                                       int otaProgress = 0);
    static std::string buildRebootPollScript();
    static std::string buildRebootHtml(const std::string &title,
                                       const std::string &heading,
                                       const std::string &message,
                                       const std::string &bootId,
                                       bool isPullUpdate);
    static std::string buildRootHtml(const ConfigManager &config,
                                     const std::string &versionStr,
                                     const std::string &buildInfo,
                                     const std::string &runningSlot,
                                     const std::string &targetBinName,
                                     const std::string &bootId = "");
    static void applyConfigFormParams(const std::map<std::string, std::string> &params, ConfigManager &config);
};
