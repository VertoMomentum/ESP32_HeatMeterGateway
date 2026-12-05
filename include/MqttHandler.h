#pragma once

#include <string>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "mqtt_client.h"
#include "cJSON.h"

class MqttHandler
{
private:
    esp_mqtt_client_handle_t m_clientHandle = nullptr;
    bool m_isConnectedState = false;
    SemaphoreHandle_t m_updateStateMutex = nullptr;
    std::string m_lastLatestVersion;
    std::string m_lastReleaseUrl;
    std::string m_lastReleaseTitle;

    void publishHaSensor(const std::string &obis, const std::string &name, const std::string &unit,
                         const std::string &devClass, const std::string &stateClass, const std::string &icon);   

public:
    MqttHandler();
    ~MqttHandler();
    static void mqttEventHandler(void *handlerArgs, esp_event_base_t base, int32_t eventId, void *eventData);
    void setup();
    void stop();
    void sendHaAutoDiscovery();
    void sendState();
    bool isConnected() const;
    void sendUpdateState(const std::string &latestVersion,
                         const std::string &releaseUrl,
                         const std::string &title,
                         int inProgressPercent = -1);
    void sendUpdateProgress(int progressPercent);
    void sendHaUpdateDiscovery();
};
