#pragma once

#include <map>
#include <string>
#include "ConfigManager.h"

class WebUiHelper
{
public:
    static std::string escapeHtml(const std::string &input);
    static std::string urlDecode(const std::string &src);
    static void parseFormBody(const std::string &body, std::map<std::string, std::string> &params);
    static std::string getPasswordPlaceholder(const std::string &password);
    static std::string buildRootHtml(const ConfigManager &config,
                                     const std::string &versionStr,
                                     const std::string &buildInfo,
                                     const std::string &runningSlot,
                                     const std::string &targetBinName);
    static void applyConfigFormParams(const std::map<std::string, std::string> &params, ConfigManager &config);
};
