#include <unity.h>
#include <string>
#include <vector>
#include <algorithm>

// Include cJSON implementation for host test
#include "cJSON.c"

#include "../mocks/mqtt_client.h"

// Provide definition of message buffer for MQTT mock
std::vector<PublishedMqttMessage> g_publishedMqttMessages;

#include "../test_common.h"
#include "MeterT550.h"
#include "MqttHandler.h"

ConfigManager configManager;
TelnetServer telnetServer;

// Mock MeterT550 methods for MqttHandler unit tests
MeterT550::MeterT550()
{
    m_sensorDataJson = cJSON_CreateObject();
}

MeterT550::~MeterT550()
{
    if (m_sensorDataJson != nullptr)
    {
        cJSON_Delete(m_sensorDataJson);
        m_sensorDataJson = nullptr;
    }
}

cJSON *MeterT550::getJsonData()
{
    return m_sensorDataJson;
}

void MeterT550::clearJsonData()
{
    if (m_sensorDataJson != nullptr)
    {
        cJSON_Delete(m_sensorDataJson);
    }
    m_sensorDataJson = cJSON_CreateObject();
}

void MeterT550::forceReading()
{
}

void MeterT550::simulateData(const std::string &line)
{
    (void)line;
}

MeterT550 meterT550;

// Include implementation under test
#include "MqttHandler.cpp"

static MqttHandler *testMqttHandler = nullptr;

void setUp(void)
{
    g_publishedMqttMessages.clear();
    g_telnetMessages.clear();
    configManager.m_mqttServer = "192.168.1.100";
    configManager.m_mqttPort = 1883;
    configManager.m_mqttTopic = "ultraheat/state";
    configManager.m_mqttUser = "";
    configManager.m_mqttPassword = "";

    testMqttHandler = new MqttHandler();
    testMqttHandler->setup();

    // Trigger connected event to set internal connected state
    esp_mqtt_event_t connEvent = {};
    connEvent.event_id = MQTT_EVENT_CONNECTED;
    MqttHandler::mqttEventHandler(testMqttHandler, nullptr, MQTT_EVENT_CONNECTED, &connEvent);
    g_publishedMqttMessages.clear();
    g_telnetMessages.clear();
}

void tearDown(void)
{
    if (testMqttHandler != nullptr)
    {
        delete testMqttHandler;
        testMqttHandler = nullptr;
    }
    meterT550.clearJsonData();
    g_publishedMqttMessages.clear();
    g_telnetMessages.clear();
}

void test_ha_discovery_total_count(void)
{
    testMqttHandler->sendHaAutoDiscovery();

    // 22 sensors + 1 read button + 2 update sensors = 25 discovery messages
    TEST_ASSERT_EQUAL_INT(25, g_publishedMqttMessages.size());
}

void test_ha_energy_sensor_discovery_payload(void)
{
    testMqttHandler->sendHaAutoDiscovery();

    auto it = std::find_if(g_publishedMqttMessages.begin(), g_publishedMqttMessages.end(),
        [](const PublishedMqttMessage &msg) {
            return msg.topic == "homeassistant/sensor/T550_6_8/config";
        });

    TEST_ASSERT_TRUE(it != g_publishedMqttMessages.end());
    TEST_ASSERT_EQUAL_INT(1, it->retain);

    cJSON *doc = cJSON_Parse(it->data.c_str());
    TEST_ASSERT_NOT_NULL(doc);

    TEST_ASSERT_EQUAL_STRING("Heat Energy", cJSON_GetObjectItem(doc, "name")->valuestring);
    TEST_ASSERT_EQUAL_STRING("ultraheat/state", cJSON_GetObjectItem(doc, "state_topic")->valuestring);
    TEST_ASSERT_EQUAL_STRING("{{ value_json['6.8'] }}", cJSON_GetObjectItem(doc, "value_template")->valuestring);
    TEST_ASSERT_EQUAL_STRING("t550_6_8", cJSON_GetObjectItem(doc, "unique_id")->valuestring);
    TEST_ASSERT_EQUAL_STRING("MWh", cJSON_GetObjectItem(doc, "unit_of_measurement")->valuestring);
    TEST_ASSERT_EQUAL_STRING("energy", cJSON_GetObjectItem(doc, "device_class")->valuestring);
    TEST_ASSERT_EQUAL_STRING("total_increasing", cJSON_GetObjectItem(doc, "state_class")->valuestring);
    TEST_ASSERT_EQUAL_STRING("mdi:fire", cJSON_GetObjectItem(doc, "icon")->valuestring);

    cJSON *dev = cJSON_GetObjectItem(doc, "device");
    TEST_ASSERT_NOT_NULL(dev);
    TEST_ASSERT_EQUAL_STRING("Landis+Gyr T550", cJSON_GetObjectItem(dev, "name")->valuestring);
    TEST_ASSERT_EQUAL_STRING("Landis+Gyr", cJSON_GetObjectItem(dev, "manufacturer")->valuestring);
    TEST_ASSERT_EQUAL_STRING("Ultraheat T550", cJSON_GetObjectItem(dev, "model")->valuestring);

    cJSON_Delete(doc);
}

void test_ha_dual_temperature_discovery_topics(void)
{
    testMqttHandler->sendHaAutoDiscovery();

    auto itFlow = std::find_if(g_publishedMqttMessages.begin(), g_publishedMqttMessages.end(),
        [](const PublishedMqttMessage &msg) {
            return msg.topic == "homeassistant/sensor/T550_9_4_0/config";
        });
    TEST_ASSERT_TRUE(itFlow != g_publishedMqttMessages.end());

    cJSON *docFlow = cJSON_Parse(itFlow->data.c_str());
    TEST_ASSERT_NOT_NULL(docFlow);
    TEST_ASSERT_EQUAL_STRING("Flow Temperature", cJSON_GetObjectItem(docFlow, "name")->valuestring);
    TEST_ASSERT_EQUAL_STRING("t550_9_4_0", cJSON_GetObjectItem(docFlow, "unique_id")->valuestring);
    TEST_ASSERT_EQUAL_STRING("{{ value_json['9.4.0'] }}", cJSON_GetObjectItem(docFlow, "value_template")->valuestring);
    cJSON_Delete(docFlow);

    auto itReturn = std::find_if(g_publishedMqttMessages.begin(), g_publishedMqttMessages.end(),
        [](const PublishedMqttMessage &msg) {
            return msg.topic == "homeassistant/sensor/T550_9_4_1/config";
        });
    TEST_ASSERT_TRUE(itReturn != g_publishedMqttMessages.end());

    cJSON *docReturn = cJSON_Parse(itReturn->data.c_str());
    TEST_ASSERT_NOT_NULL(docReturn);
    TEST_ASSERT_EQUAL_STRING("Return Temperature", cJSON_GetObjectItem(docReturn, "name")->valuestring);
    TEST_ASSERT_EQUAL_STRING("t550_9_4_1", cJSON_GetObjectItem(docReturn, "unique_id")->valuestring);
    TEST_ASSERT_EQUAL_STRING("{{ value_json['9.4.1'] }}", cJSON_GetObjectItem(docReturn, "value_template")->valuestring);
    cJSON_Delete(docReturn);
}

void test_ha_previous_year_topic_sanitization(void)
{
    testMqttHandler->sendHaAutoDiscovery();

    auto itPrevFlow = std::find_if(g_publishedMqttMessages.begin(), g_publishedMqttMessages.end(),
        [](const PublishedMqttMessage &msg) {
            return msg.topic == "homeassistant/sensor/T550_9_4_01_0/config";
        });
    TEST_ASSERT_TRUE(itPrevFlow != g_publishedMqttMessages.end());

    cJSON *doc = cJSON_Parse(itPrevFlow->data.c_str());
    TEST_ASSERT_NOT_NULL(doc);
    TEST_ASSERT_EQUAL_STRING("t550_9_4_01_0", cJSON_GetObjectItem(doc, "unique_id")->valuestring);
    TEST_ASSERT_EQUAL_STRING("{{ value_json['9.4*01.0'] }}", cJSON_GetObjectItem(doc, "value_template")->valuestring);
    cJSON_Delete(doc);
}

void test_ha_button_discovery(void)
{
    testMqttHandler->sendHaAutoDiscovery();

    auto itBtn = std::find_if(g_publishedMqttMessages.begin(), g_publishedMqttMessages.end(),
        [](const PublishedMqttMessage &msg) {
            return msg.topic == "homeassistant/button/T550_read/config";
        });
    TEST_ASSERT_TRUE(itBtn != g_publishedMqttMessages.end());

    cJSON *doc = cJSON_Parse(itBtn->data.c_str());
    TEST_ASSERT_NOT_NULL(doc);
    TEST_ASSERT_EQUAL_STRING("Read Meter Now", cJSON_GetObjectItem(doc, "name")->valuestring);
    TEST_ASSERT_EQUAL_STRING("ultraheat/command", cJSON_GetObjectItem(doc, "command_topic")->valuestring);
    TEST_ASSERT_EQUAL_STRING("READ", cJSON_GetObjectItem(doc, "payload_press")->valuestring);
    TEST_ASSERT_EQUAL_STRING("t550_button_read", cJSON_GetObjectItem(doc, "unique_id")->valuestring);
    cJSON_Delete(doc);
}

void test_send_state_publishes_json_and_clears_data(void)
{
    cJSON_AddNumberToObject(meterT550.getJsonData(), "6.8", 12.345);
    cJSON_AddNumberToObject(meterT550.getJsonData(), "6.26", 78.90);

    g_publishedMqttMessages.clear();
    testMqttHandler->sendState();

    TEST_ASSERT_EQUAL_INT(1, g_publishedMqttMessages.size());
    TEST_ASSERT_EQUAL_STRING("ultraheat/state", g_publishedMqttMessages[0].topic.c_str());
    TEST_ASSERT_EQUAL_INT(1, g_publishedMqttMessages[0].qos);
    TEST_ASSERT_EQUAL_INT(1, g_publishedMqttMessages[0].retain);

    cJSON *payloadDoc = cJSON_Parse(g_publishedMqttMessages[0].data.c_str());
    TEST_ASSERT_NOT_NULL(payloadDoc);

    cJSON *energyItem = cJSON_GetObjectItem(payloadDoc, "6.8");
    TEST_ASSERT_NOT_NULL(energyItem);
    TEST_ASSERT_DOUBLE_WITHIN(0.001, 12.345, energyItem->valuedouble);

    cJSON *volItem = cJSON_GetObjectItem(payloadDoc, "6.26");
    TEST_ASSERT_NOT_NULL(volItem);
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 78.90, volItem->valuedouble);

    cJSON_Delete(payloadDoc);

    // Verify meter data is cleared after sendState
    TEST_ASSERT_EQUAL_INT(0, cJSON_GetArraySize(meterT550.getJsonData()));
}

void test_incoming_read_command_handling(void)
{
    char topicBuf[] = "ultraheat/command";
    char dataBuf[] = "read";

    esp_mqtt_event_t dataEvent = {};
    dataEvent.event_id = MQTT_EVENT_DATA;
    dataEvent.topic = topicBuf;
    dataEvent.topic_len = sizeof(topicBuf) - 1;
    dataEvent.data = dataBuf;
    dataEvent.data_len = sizeof(dataBuf) - 1;

    MqttHandler::mqttEventHandler(testMqttHandler, nullptr, MQTT_EVENT_DATA, &dataEvent);
    TEST_ASSERT_TRUE(testMqttHandler->isConnected());
}

void test_mqtt_events_and_commands(void)
{
    char cmdTopic[] = "ultraheat/command";
    char checkData[] = "check_update";
    esp_mqtt_event_t checkEvent = {};
    checkEvent.event_id = MQTT_EVENT_DATA;
    checkEvent.topic = cmdTopic;
    checkEvent.topic_len = sizeof(cmdTopic) - 1;
    checkEvent.data = checkData;
    checkEvent.data_len = sizeof(checkData) - 1;
    MqttHandler::mqttEventHandler(testMqttHandler, nullptr, MQTT_EVENT_DATA, &checkEvent);

    char installTopic[] = "ultraheat/update/install";
    char installData[] = "install";
    esp_mqtt_event_t installEvent = {};
    installEvent.event_id = MQTT_EVENT_DATA;
    installEvent.topic = installTopic;
    installEvent.topic_len = sizeof(installTopic) - 1;
    installEvent.data = installData;
    installEvent.data_len = sizeof(installData) - 1;
    MqttHandler::mqttEventHandler(testMqttHandler, nullptr, MQTT_EVENT_DATA, &installEvent);

    esp_mqtt_event_t errEvent = {};
    errEvent.event_id = MQTT_EVENT_ERROR;
    MqttHandler::mqttEventHandler(testMqttHandler, nullptr, MQTT_EVENT_ERROR, &errEvent);

    esp_mqtt_event_t pubEvent = {};
    pubEvent.event_id = MQTT_EVENT_PUBLISHED;
    MqttHandler::mqttEventHandler(testMqttHandler, nullptr, MQTT_EVENT_PUBLISHED, &pubEvent);

    esp_mqtt_event_t discEvent = {};
    discEvent.event_id = MQTT_EVENT_DISCONNECTED;
    MqttHandler::mqttEventHandler(testMqttHandler, nullptr, MQTT_EVENT_DISCONNECTED, &discEvent);
    TEST_ASSERT_FALSE(testMqttHandler->isConnected());
}

void test_send_update_state_and_empty_state(void)
{
    g_publishedMqttMessages.clear();

    // Empty sensor data should not publish
    testMqttHandler->sendState();
    TEST_ASSERT_EQUAL_INT(0, g_publishedMqttMessages.size());

    // Trigger via global hook with data
    cJSON_AddNumberToObject(meterT550.getJsonData(), "6.8", 1.5);
    triggerMqttPublish();
    TEST_ASSERT_EQUAL_INT(1, g_publishedMqttMessages.size());
    TEST_ASSERT_EQUAL_INT(1, g_publishedMqttMessages[0].qos);
    TEST_ASSERT_EQUAL_INT(1, g_publishedMqttMessages[0].retain);

    // Publish firmware update state
    g_publishedMqttMessages.clear();
    testMqttHandler->sendUpdateState("v1.2.0", "https://github.com/example/release", "Release v1.2.0");
    TEST_ASSERT_EQUAL_INT(1, g_publishedMqttMessages.size());
    TEST_ASSERT_EQUAL_STRING("ultraheat/update/state", g_publishedMqttMessages[0].topic.c_str());
    TEST_ASSERT_EQUAL_INT(1, g_publishedMqttMessages[0].qos);
    TEST_ASSERT_EQUAL_INT(1, g_publishedMqttMessages[0].retain);

    cJSON *doc = cJSON_Parse(g_publishedMqttMessages[0].data.c_str());
    TEST_ASSERT_NOT_NULL(doc);
    TEST_ASSERT_EQUAL_STRING("v1.2.0", cJSON_GetObjectItem(doc, "latest_version")->valuestring);
    cJSON *inProgressItem = cJSON_GetObjectItem(doc, "in_progress");
    TEST_ASSERT_NOT_NULL(inProgressItem);
    TEST_ASSERT_TRUE(cJSON_IsFalse(inProgressItem));
    cJSON *updatePercentageItem = cJSON_GetObjectItem(doc, "update_percentage");
    TEST_ASSERT_NOT_NULL(updatePercentageItem);
    TEST_ASSERT_TRUE(cJSON_IsNull(updatePercentageItem));
    cJSON_Delete(doc);
}

void test_setup_with_credentials_and_empty_broker(void)
{
    configManager.m_mqttUser = "user";
    configManager.m_mqttPassword = "password";
    MqttHandler authHandler;
    authHandler.setup();

    configManager.m_mqttServer = "";
    MqttHandler emptyHandler;
    emptyHandler.setup();
    TEST_ASSERT_FALSE(emptyHandler.isConnected());
}

void test_mqtt_error_connection_refused_logs_to_telnet(void)
{
    struct RefusalCase
    {
        esp_mqtt_connect_return_code_t code;
        const char *expectedMessage;
    };

    const RefusalCase cases[] = {
        {MQTT_CONNECTION_ACCEPTED, "[MQTT] Connection refused: Connection accepted\r\n"},
        {MQTT_CONNECTION_REFUSE_PROTOCOL, "[MQTT] Connection refused: Wrong protocol\r\n"},
        {MQTT_CONNECTION_REFUSE_ID_REJECTED, "[MQTT] Connection refused: ID rejected\r\n"},
        {MQTT_CONNECTION_REFUSE_SERVER_UNAVAILABLE, "[MQTT] Connection refused: Server unavailable\r\n"},
        {MQTT_CONNECTION_REFUSE_BAD_USERNAME, "[MQTT] Connection refused: Bad username\r\n"},
        {MQTT_CONNECTION_REFUSE_NOT_AUTHORIZED, "[MQTT] Connection refused: Not authorized\r\n"},
        {static_cast<esp_mqtt_connect_return_code_t>(99), "[MQTT] Connection refused: Unknown reason\r\n"}
    };

    for (const RefusalCase &testCase : cases)
    {
        g_telnetMessages.clear();
        esp_mqtt_error_codes_t errorCodes = {};
        errorCodes.error_type = MQTT_ERROR_TYPE_CONNECTION_REFUSED;
        errorCodes.connect_return_code = testCase.code;

        esp_mqtt_event_t errEvent = {};
        errEvent.event_id = MQTT_EVENT_ERROR;
        errEvent.error_handle = &errorCodes;

        MqttHandler::mqttEventHandler(testMqttHandler, nullptr, MQTT_EVENT_ERROR, &errEvent);

        TEST_ASSERT_EQUAL_INT(1, g_telnetMessages.size());
        TEST_ASSERT_EQUAL_STRING(testCase.expectedMessage, g_telnetMessages[0].c_str());
    }
}

void test_mqtt_error_tcp_transport_and_other_types(void)
{
    g_telnetMessages.clear();
    esp_mqtt_error_codes_t tcpError = {};
    tcpError.error_type = MQTT_ERROR_TYPE_TCP_TRANSPORT;
    tcpError.esp_tls_last_esp_err = ESP_FAIL;
    tcpError.esp_transport_sock_errno = 113;

    esp_mqtt_event_t tcpEvent = {};
    tcpEvent.event_id = MQTT_EVENT_ERROR;
    tcpEvent.error_handle = &tcpError;

    MqttHandler::mqttEventHandler(testMqttHandler, nullptr, MQTT_EVENT_ERROR, &tcpEvent);

    TEST_ASSERT_EQUAL_INT(1, g_telnetMessages.size());
    TEST_ASSERT_TRUE(g_telnetMessages[0].find("[MQTT] TCP transport error:") != std::string::npos);
    TEST_ASSERT_TRUE(g_telnetMessages[0].find("ESP_FAIL") != std::string::npos);
    TEST_ASSERT_TRUE(g_telnetMessages[0].find("sock_errno=113") != std::string::npos);

    g_telnetMessages.clear();
    esp_mqtt_error_codes_t otherError = {};
    otherError.error_type = MQTT_ERROR_TYPE_SUBSCRIBE_FAILED;

    esp_mqtt_event_t otherEvent = {};
    otherEvent.event_id = MQTT_EVENT_ERROR;
    otherEvent.error_handle = &otherError;

    MqttHandler::mqttEventHandler(testMqttHandler, nullptr, MQTT_EVENT_ERROR, &otherEvent);

    TEST_ASSERT_EQUAL_INT(1, g_telnetMessages.size());
    TEST_ASSERT_EQUAL_STRING("[MQTT] Error occurred (error_type=3)\r\n", g_telnetMessages[0].c_str());
}

void test_mqtt_error_null_event_and_null_error_handle(void)
{
    g_telnetMessages.clear();
    esp_mqtt_event_t nullHandleEvent = {};
    nullHandleEvent.event_id = MQTT_EVENT_ERROR;
    nullHandleEvent.error_handle = nullptr;

    MqttHandler::mqttEventHandler(testMqttHandler, nullptr, MQTT_EVENT_ERROR, &nullHandleEvent);

    TEST_ASSERT_EQUAL_INT(1, g_telnetMessages.size());
    TEST_ASSERT_EQUAL_STRING("[MQTT] Error occurred (no error details)\r\n", g_telnetMessages[0].c_str());

    g_telnetMessages.clear();
    MqttHandler::mqttEventHandler(testMqttHandler, nullptr, MQTT_EVENT_ERROR, nullptr);

    TEST_ASSERT_EQUAL_INT(1, g_telnetMessages.size());
    TEST_ASSERT_EQUAL_STRING("[MQTT] Error occurred (no error details)\r\n", g_telnetMessages[0].c_str());
}

void test_mqtt_connect_publishes_current_firmware_update_state(void)
{
    g_publishedMqttMessages.clear();

    esp_mqtt_event_t connEvent = {};
    connEvent.event_id = MQTT_EVENT_CONNECTED;
    MqttHandler::mqttEventHandler(testMqttHandler, nullptr, MQTT_EVENT_CONNECTED, &connEvent);

    // 25 auto-discovery messages + 1 current firmware update state message
    TEST_ASSERT_EQUAL_INT(26, g_publishedMqttMessages.size());

    const PublishedMqttMessage &lastMsg = g_publishedMqttMessages.back();
    TEST_ASSERT_EQUAL_STRING("ultraheat/update/state", lastMsg.topic.c_str());
    TEST_ASSERT_EQUAL_INT(1, lastMsg.qos);
    TEST_ASSERT_EQUAL_INT(1, lastMsg.retain);

    cJSON *doc = cJSON_Parse(lastMsg.data.c_str());
    TEST_ASSERT_NOT_NULL(doc);

    const esp_app_desc_t *appDesc = esp_app_get_description();
    cJSON *installedItem = cJSON_GetObjectItem(doc, "installed_version");
    cJSON *latestItem = cJSON_GetObjectItem(doc, "latest_version");
    TEST_ASSERT_NOT_NULL(installedItem);
    TEST_ASSERT_NOT_NULL(latestItem);
    TEST_ASSERT_EQUAL_STRING(appDesc->version, installedItem->valuestring);
    TEST_ASSERT_EQUAL_STRING(appDesc->version, latestItem->valuestring);
    cJSON *inProgressItem = cJSON_GetObjectItem(doc, "in_progress");
    TEST_ASSERT_NOT_NULL(inProgressItem);
    TEST_ASSERT_TRUE(cJSON_IsFalse(inProgressItem));
    cJSON *updatePercentageItem = cJSON_GetObjectItem(doc, "update_percentage");
    TEST_ASSERT_NOT_NULL(updatePercentageItem);
    TEST_ASSERT_TRUE(cJSON_IsNull(updatePercentageItem));
    TEST_ASSERT_NULL(cJSON_GetObjectItem(doc, "release_url"));
    TEST_ASSERT_NULL(cJSON_GetObjectItem(doc, "title"));

    cJSON_Delete(doc);
}

void test_send_update_state_ignored_when_disconnected(void)
{
    esp_mqtt_event_t discEvent = {};
    discEvent.event_id = MQTT_EVENT_DISCONNECTED;
    MqttHandler::mqttEventHandler(testMqttHandler, nullptr, MQTT_EVENT_DISCONNECTED, &discEvent);
    TEST_ASSERT_FALSE(testMqttHandler->isConnected());

    g_publishedMqttMessages.clear();
    testMqttHandler->sendUpdateState("v2.0.0", "https://github.com/example/release", "Release v2.0.0");
    TEST_ASSERT_EQUAL_INT(0, g_publishedMqttMessages.size());
}

void test_send_update_state_with_in_progress_percentage_and_clamping(void)
{
    g_publishedMqttMessages.clear();
    testMqttHandler->sendUpdateState("v2.0.0", "https://github.com/example/v2", "Release v2.0.0", 42);
    TEST_ASSERT_EQUAL_INT(1, g_publishedMqttMessages.size());

    cJSON *doc = cJSON_Parse(g_publishedMqttMessages[0].data.c_str());
    TEST_ASSERT_NOT_NULL(doc);
    TEST_ASSERT_EQUAL_STRING("v2.0.0", cJSON_GetObjectItem(doc, "latest_version")->valuestring);
    cJSON *inProgress = cJSON_GetObjectItem(doc, "in_progress");
    TEST_ASSERT_NOT_NULL(inProgress);
    TEST_ASSERT_TRUE(cJSON_IsTrue(inProgress));
    cJSON *updatePercentage = cJSON_GetObjectItem(doc, "update_percentage");
    TEST_ASSERT_NOT_NULL(updatePercentage);
    TEST_ASSERT_TRUE(cJSON_IsNumber(updatePercentage));
    TEST_ASSERT_EQUAL_INT(42, updatePercentage->valueint);
    cJSON_Delete(doc);

    // Clamp > 100 to 100
    g_publishedMqttMessages.clear();
    testMqttHandler->sendUpdateState("v2.0.0", "", "", 150);
    TEST_ASSERT_EQUAL_INT(1, g_publishedMqttMessages.size());

    doc = cJSON_Parse(g_publishedMqttMessages[0].data.c_str());
    TEST_ASSERT_NOT_NULL(doc);
    inProgress = cJSON_GetObjectItem(doc, "in_progress");
    TEST_ASSERT_NOT_NULL(inProgress);
    TEST_ASSERT_TRUE(cJSON_IsTrue(inProgress));
    updatePercentage = cJSON_GetObjectItem(doc, "update_percentage");
    TEST_ASSERT_NOT_NULL(updatePercentage);
    TEST_ASSERT_TRUE(cJSON_IsNumber(updatePercentage));
    TEST_ASSERT_EQUAL_INT(100, updatePercentage->valueint);
    cJSON_Delete(doc);
}

void test_send_update_progress_preserves_metadata_and_resets(void)
{
    testMqttHandler->sendUpdateState("v2.1.0", "https://github.com/example/v2.1", "Release v2.1.0");
    g_publishedMqttMessages.clear();

    // Active progress preserves cached release metadata
    testMqttHandler->sendUpdateProgress(0);
    testMqttHandler->sendUpdateProgress(60);
    testMqttHandler->sendUpdateProgress(100);
    // Negative progress resets in_progress to false and update_percentage to null (e.g. on failure)
    testMqttHandler->sendUpdateProgress(-1);

    TEST_ASSERT_EQUAL_INT(4, g_publishedMqttMessages.size());

    const int expectedProgress[3] = {0, 60, 100};
    for (int i = 0; i < 3; ++i)
    {
        TEST_ASSERT_EQUAL_STRING("ultraheat/update/state", g_publishedMqttMessages[i].topic.c_str());
        cJSON *doc = cJSON_Parse(g_publishedMqttMessages[i].data.c_str());
        TEST_ASSERT_NOT_NULL(doc);
        TEST_ASSERT_EQUAL_STRING("v2.1.0", cJSON_GetObjectItem(doc, "latest_version")->valuestring);
        TEST_ASSERT_EQUAL_STRING("https://github.com/example/v2.1", cJSON_GetObjectItem(doc, "release_url")->valuestring);
        TEST_ASSERT_EQUAL_STRING("Release v2.1.0", cJSON_GetObjectItem(doc, "title")->valuestring);
        cJSON *inProgress = cJSON_GetObjectItem(doc, "in_progress");
        TEST_ASSERT_NOT_NULL(inProgress);
        TEST_ASSERT_TRUE(cJSON_IsTrue(inProgress));
        cJSON *updatePercentage = cJSON_GetObjectItem(doc, "update_percentage");
        TEST_ASSERT_NOT_NULL(updatePercentage);
        TEST_ASSERT_TRUE(cJSON_IsNumber(updatePercentage));
        TEST_ASSERT_EQUAL_INT(expectedProgress[i], updatePercentage->valueint);
        cJSON_Delete(doc);
    }

    cJSON *resetDoc = cJSON_Parse(g_publishedMqttMessages[3].data.c_str());
    TEST_ASSERT_NOT_NULL(resetDoc);
    TEST_ASSERT_EQUAL_STRING("v2.1.0", cJSON_GetObjectItem(resetDoc, "latest_version")->valuestring);
    cJSON *resetInProgress = cJSON_GetObjectItem(resetDoc, "in_progress");
    TEST_ASSERT_NOT_NULL(resetInProgress);
    TEST_ASSERT_TRUE(cJSON_IsFalse(resetInProgress));
    cJSON *resetUpdatePercentage = cJSON_GetObjectItem(resetDoc, "update_percentage");
    TEST_ASSERT_NOT_NULL(resetUpdatePercentage);
    TEST_ASSERT_TRUE(cJSON_IsNull(resetUpdatePercentage));
    cJSON_Delete(resetDoc);
}

void test_send_update_progress_fallback_when_no_prior_state(void)
{
    // New handler where sendUpdateState has not been called yet
    MqttHandler freshHandler;
    freshHandler.setup();

    // Connected state without calling sendUpdateState first: simulate by passing empty latest version
    esp_mqtt_event_t connEvent = {};
    connEvent.event_id = MQTT_EVENT_CONNECTED;
    MqttHandler::mqttEventHandler(&freshHandler, nullptr, MQTT_EVENT_CONNECTED, &connEvent);
    freshHandler.sendUpdateState("", "", "");
    g_publishedMqttMessages.clear();

    freshHandler.sendUpdateProgress(25);
    TEST_ASSERT_EQUAL_INT(1, g_publishedMqttMessages.size());

    const esp_app_desc_t *appDesc = esp_app_get_description();
    cJSON *doc = cJSON_Parse(g_publishedMqttMessages[0].data.c_str());
    TEST_ASSERT_NOT_NULL(doc);
    TEST_ASSERT_EQUAL_STRING(appDesc->version, cJSON_GetObjectItem(doc, "latest_version")->valuestring);
    cJSON *inProgress = cJSON_GetObjectItem(doc, "in_progress");
    TEST_ASSERT_NOT_NULL(inProgress);
    TEST_ASSERT_TRUE(cJSON_IsTrue(inProgress));
    cJSON *updatePercentage = cJSON_GetObjectItem(doc, "update_percentage");
    TEST_ASSERT_NOT_NULL(updatePercentage);
    TEST_ASSERT_TRUE(cJSON_IsNumber(updatePercentage));
    TEST_ASSERT_EQUAL_INT(25, updatePercentage->valueint);
    cJSON_Delete(doc);
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();
    RUN_TEST(test_ha_discovery_total_count);
    RUN_TEST(test_ha_energy_sensor_discovery_payload);
    RUN_TEST(test_ha_dual_temperature_discovery_topics);
    RUN_TEST(test_ha_previous_year_topic_sanitization);
    RUN_TEST(test_ha_button_discovery);
    RUN_TEST(test_send_state_publishes_json_and_clears_data);
    RUN_TEST(test_incoming_read_command_handling);
    RUN_TEST(test_mqtt_events_and_commands);
    RUN_TEST(test_send_update_state_and_empty_state);
    RUN_TEST(test_setup_with_credentials_and_empty_broker);
    RUN_TEST(test_mqtt_error_connection_refused_logs_to_telnet);
    RUN_TEST(test_mqtt_error_tcp_transport_and_other_types);
    RUN_TEST(test_mqtt_error_null_event_and_null_error_handle);
    RUN_TEST(test_mqtt_connect_publishes_current_firmware_update_state);
    RUN_TEST(test_send_update_state_ignored_when_disconnected);
    RUN_TEST(test_send_update_state_with_in_progress_percentage_and_clamping);
    RUN_TEST(test_send_update_progress_preserves_metadata_and_resets);
    RUN_TEST(test_send_update_progress_fallback_when_no_prior_state);
    return UNITY_END();
}