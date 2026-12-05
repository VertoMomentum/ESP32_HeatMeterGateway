#include "WebUiHelper.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <sstream>

std::string WebUiHelper::escapeJson(const std::string &input)
{
    std::string escaped;
    escaped.reserve(input.length());

    for (unsigned char c : input)
    {
        switch (c)
        {
            case '"':
                escaped += "\\\"";
                break;
            case '\\':
                escaped += "\\\\";
                break;
            case '\b':
                escaped += "\\b";
                break;
            case '\f':
                escaped += "\\f";
                break;
            case '\n':
                escaped += "\\n";
                break;
            case '\r':
                escaped += "\\r";
                break;
            case '\t':
                escaped += "\\t";
                break;
            case '<':
                escaped += "\\u003c";
                break;
            case '>':
                escaped += "\\u003e";
                break;
            default:
                if (c < 0x20)
                {
                    char hexBuf[7];
                    std::snprintf(hexBuf, sizeof(hexBuf), "\\u%04x", static_cast<unsigned int>(c));
                    escaped += hexBuf;
                }
                else
                {
                    escaped += static_cast<char>(c);
                }
                break;
        }
    }

    return escaped;
}

std::string WebUiHelper::urlDecode(const std::string &src)
{
    std::string result;
    result.reserve(src.length());

    for (size_t i = 0; i < src.length(); ++i)
    {
        if (src[i] == '+')
        {
            result += ' ';
        }
        else if (src[i] == '%' && i + 2 < src.length() &&
                 std::isxdigit(static_cast<unsigned char>(src[i + 1])) &&
                 std::isxdigit(static_cast<unsigned char>(src[i + 2])))
        {
            int hexVal = 0;
            std::sscanf(src.substr(i + 1, 2).c_str(), "%x", &hexVal);
            result += static_cast<char>(hexVal);
            i += 2;
        }
        else
        {
            result += src[i];
        }
    }

    return result;
}

void WebUiHelper::parseFormBody(const std::string &body, std::map<std::string, std::string> &params)
{
    std::istringstream stream(body);
    std::string pair;

    while (std::getline(stream, pair, '&'))
    {
        size_t equalPos = pair.find('=');
        if (equalPos != std::string::npos)
        {
            std::string key = urlDecode(pair.substr(0, equalPos));
            std::string value = urlDecode(pair.substr(equalPos + 1));
            params[key] = value;
        }
    }
}

std::string WebUiHelper::formatBootId(uint32_t randomValue)
{
    char bootIdBuf[9];
    std::snprintf(bootIdBuf, sizeof(bootIdBuf), "%08lx", static_cast<unsigned long>(randomValue));
    return std::string(bootIdBuf);
}

std::string WebUiHelper::otaStateToString(OtaState state)
{
    switch (state)
    {
        case OtaState::Idle:
            return "idle";
        case OtaState::Updating:
            return "updating";
        case OtaState::Rebooting:
            return "rebooting";
        case OtaState::Failed:
            return "failed";
        default:
            return "unknown";
    }
}

std::string WebUiHelper::buildStatusJson(const std::string &bootId,
                                         OtaState otaState,
                                         const std::string &otaError,
                                         int otaProgress)
{
    int clampedProgress = std::max(0, std::min(100, otaProgress));
    std::string json = "{\"bootId\":\"" + escapeJson(bootId) +
                       "\",\"otaState\":\"" + otaStateToString(otaState) +
                       "\",\"otaProgress\":" + std::to_string(clampedProgress);
    if (!otaError.empty())
    {
        json += ",\"otaError\":\"" + escapeJson(otaError) + "\"";
    }
    json += "}";
    return json;
}

std::string WebUiHelper::buildConfigJson(const ConfigManager &config,
                                         const std::string &versionStr,
                                         const std::string &buildInfo,
                                         const std::string &runningSlot,
                                         const std::string &targetBinName,
                                         const std::string &bootId)
{
    auto boolToJson = [](bool value) -> const char *
    {
        return value ? "true" : "false";
    };

    std::string json;
    json.reserve(512);
    json += "{\"version\":\"" + escapeJson(versionStr) + "\"";
    json += ",\"buildInfo\":\"" + escapeJson(buildInfo) + "\"";
    json += ",\"runningSlot\":\"" + escapeJson(runningSlot) + "\"";
    json += ",\"targetBin\":\"" + escapeJson(targetBinName) + "\"";
    json += ",\"bootId\":\"" + escapeJson(bootId) + "\"";
    json += ",\"wifiSsid\":\"" + escapeJson(config.m_wifiSsid) + "\"";
    json += ",\"wifiPasswordSet\":";
    json += boolToJson(!config.m_wifiPassword.empty());
    json += ",\"mqttServer\":\"" + escapeJson(config.m_mqttServer) + "\"";
    json += ",\"mqttPort\":" + std::to_string(config.m_mqttPort);
    json += ",\"mqttUser\":\"" + escapeJson(config.m_mqttUser) + "\"";
    json += ",\"mqttPasswordSet\":";
    json += boolToJson(!config.m_mqttPassword.empty());
    json += ",\"mqttTopic\":\"" + escapeJson(config.m_mqttTopic) + "\"";
    json += ",\"readIntervalSeconds\":" + std::to_string(config.m_readIntervalSeconds);
    json += ",\"dummyMode\":";
    json += boolToJson(config.m_dummyMode);
    json += ",\"githubRepo\":\"" + escapeJson(config.m_githubRepo) + "\"";
    json += ",\"githubAutoCheck\":";
    json += boolToJson(config.m_githubAutoCheck);
    json += ",\"githubAutoUpdate\":";
    json += boolToJson(config.m_githubAutoUpdate);
    json += ",\"githubIncludePrerelease\":";
    json += boolToJson(config.m_githubIncludePrerelease);
    json += ",\"githubIncludeNightly\":";
    json += boolToJson(config.m_githubIncludeNightly);
    json += "}";
    return json;
}

void WebUiHelper::applyConfigFormParams(const std::map<std::string, std::string> &params, ConfigManager &config)
{
    auto it = params.find("wifi_ssid");
    if (it != params.end())
    {
        config.m_wifiSsid = it->second;
    }

    // Preserve stored WiFi password when the field is omitted or submitted empty
    it = params.find("wifi_pass");
    if (it != params.end() && !it->second.empty())
    {
        config.m_wifiPassword = it->second;
    }

    it = params.find("mqtt_server");
    if (it != params.end())
    {
        config.m_mqttServer = it->second;
    }

    it = params.find("mqtt_port");
    if (it != params.end())
    {
        config.m_mqttPort = static_cast<uint16_t>(std::atoi(it->second.c_str()));
    }

    // Clearing mqtt_user also clears mqtt_pass so switching to an unauthenticated broker is possible
    bool mqttUserCleared = false;
    it = params.find("mqtt_user");
    if (it != params.end())
    {
        config.m_mqttUser = it->second;
        if (config.m_mqttUser.empty())
        {
            config.m_mqttPassword.clear();
            mqttUserCleared = true;
        }
    }

    // Preserve stored MQTT password when the field is omitted or submitted empty (unless user was cleared)
    it = params.find("mqtt_pass");
    if (!mqttUserCleared && it != params.end() && !it->second.empty())
    {
        config.m_mqttPassword = it->second;
    }

    it = params.find("mqtt_topic");
    if (it != params.end())
    {
        config.m_mqttTopic = it->second;
    }

    it = params.find("read_interval_s");
    if (it != params.end())
    {
        config.m_readIntervalSeconds = static_cast<uint32_t>(std::atoi(it->second.c_str()));
    }

    it = params.find("dummy_mode");
    config.m_dummyMode = (it != params.end() && it->second == "1");
}
