#include <unity.h>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

// Include cJSON implementation for host JSON validation
#include "cJSON.c"

#include "ConfigManager.h"
#include "WebUiHelper.h"

// Include implementation under test
#include "WebUiHelper.cpp"

static ConfigManager *testConfig = nullptr;

static std::string readTextFile(const std::string &path)
{
    std::ifstream file(path);
    TEST_ASSERT_TRUE_MESSAGE(file.is_open(), ("Failed to open file: " + path).c_str());
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

void setUp(void)
{
    testConfig = new ConfigManager();
}

void tearDown(void)
{
    if (testConfig != nullptr)
    {
        delete testConfig;
        testConfig = nullptr;
    }
}

void test_url_decode_and_parse_form_body(void)
{
    TEST_ASSERT_EQUAL_STRING("My Home WiFi", WebUiHelper::urlDecode("My+Home+WiFi").c_str());
    TEST_ASSERT_EQUAL_STRING("p@ss&w'rd=1", WebUiHelper::urlDecode("p%40ss%26w%27rd%3D1").c_str());
    TEST_ASSERT_EQUAL_STRING("100%ZZ", WebUiHelper::urlDecode("100%ZZ").c_str());
    TEST_ASSERT_EQUAL_STRING("trail%2", WebUiHelper::urlDecode("trail%2").c_str());

    std::map<std::string, std::string> params;
    WebUiHelper::parseFormBody("wifi_ssid=Home+Net&wifi_pass=&mqtt_user=u%261&malformedpair&mqtt_port=1883", params);

    TEST_ASSERT_EQUAL_UINT(4, params.size());
    TEST_ASSERT_EQUAL_STRING("Home Net", params["wifi_ssid"].c_str());
    TEST_ASSERT_EQUAL_STRING("", params["wifi_pass"].c_str());
    TEST_ASSERT_EQUAL_STRING("u&1", params["mqtt_user"].c_str());
    TEST_ASSERT_EQUAL_STRING("1883", params["mqtt_port"].c_str());
}

void test_apply_config_preserves_passwords_on_empty_submit(void)
{
    testConfig->m_wifiSsid = "OldSsid";
    testConfig->m_wifiPassword = "ExistingWifiPassword";
    testConfig->m_mqttServer = "192.168.1.10";
    testConfig->m_mqttPort = 1883;
    testConfig->m_mqttUser = "existingUser";
    testConfig->m_mqttPassword = "ExistingMqttPassword";
    testConfig->m_mqttTopic = "ultraheat/state";
    testConfig->m_readIntervalSeconds = 3600;
    testConfig->m_dummyMode = false;

    std::map<std::string, std::string> params;
    WebUiHelper::parseFormBody(
        "wifi_ssid=NewSsid&wifi_pass=&mqtt_server=10.0.0.5&mqtt_port=1884"
        "&mqtt_user=existingUser&mqtt_pass=&mqtt_topic=custom%2Ftopic&read_interval_s=600&dummy_mode=1",
        params);

    WebUiHelper::applyConfigFormParams(params, *testConfig);

    TEST_ASSERT_EQUAL_STRING("NewSsid", testConfig->m_wifiSsid.c_str());
    TEST_ASSERT_EQUAL_STRING("ExistingWifiPassword", testConfig->m_wifiPassword.c_str());
    TEST_ASSERT_EQUAL_STRING("10.0.0.5", testConfig->m_mqttServer.c_str());
    TEST_ASSERT_EQUAL_UINT16(1884, testConfig->m_mqttPort);
    TEST_ASSERT_EQUAL_STRING("existingUser", testConfig->m_mqttUser.c_str());
    TEST_ASSERT_EQUAL_STRING("ExistingMqttPassword", testConfig->m_mqttPassword.c_str());
    TEST_ASSERT_EQUAL_STRING("custom/topic", testConfig->m_mqttTopic.c_str());
    TEST_ASSERT_EQUAL_UINT32(600, testConfig->m_readIntervalSeconds);
    TEST_ASSERT_TRUE(testConfig->m_dummyMode);
}

void test_apply_config_updates_passwords_when_non_empty(void)
{
    testConfig->m_wifiPassword = "OldWifiPassword";
    testConfig->m_mqttUser = "oldUser";
    testConfig->m_mqttPassword = "OldMqttPassword";

    std::map<std::string, std::string> params;
    WebUiHelper::parseFormBody(
        "wifi_ssid=Home&wifi_pass=New%26Wifi%27Pass&mqtt_user=newUser&mqtt_pass=NewMqttPass%21",
        params);

    WebUiHelper::applyConfigFormParams(params, *testConfig);

    TEST_ASSERT_EQUAL_STRING("New&Wifi'Pass", testConfig->m_wifiPassword.c_str());
    TEST_ASSERT_EQUAL_STRING("newUser", testConfig->m_mqttUser.c_str());
    TEST_ASSERT_EQUAL_STRING("NewMqttPass!", testConfig->m_mqttPassword.c_str());
}

void test_apply_config_clears_mqtt_password_when_mqtt_user_empty(void)
{
    testConfig->m_wifiPassword = "KeepWifiPassword";
    testConfig->m_mqttUser = "authUser";
    testConfig->m_mqttPassword = "SecretMqttPassword";

    std::map<std::string, std::string> params;
    WebUiHelper::parseFormBody("wifi_pass=&mqtt_user=&mqtt_pass=", params);
    WebUiHelper::applyConfigFormParams(params, *testConfig);

    TEST_ASSERT_EQUAL_STRING("KeepWifiPassword", testConfig->m_wifiPassword.c_str());
    TEST_ASSERT_EQUAL_STRING("", testConfig->m_mqttUser.c_str());
    TEST_ASSERT_EQUAL_STRING("", testConfig->m_mqttPassword.c_str());

    // Even if a password value is sent alongside an empty mqtt_user, password must remain cleared
    testConfig->m_mqttUser = "authUser";
    testConfig->m_mqttPassword = "SecretMqttPassword";

    params.clear();
    WebUiHelper::parseFormBody("mqtt_user=&mqtt_pass=StaleAutofill", params);
    WebUiHelper::applyConfigFormParams(params, *testConfig);

    TEST_ASSERT_EQUAL_STRING("", testConfig->m_mqttUser.c_str());
    TEST_ASSERT_EQUAL_STRING("", testConfig->m_mqttPassword.c_str());
}

void test_apply_config_missing_password_keys_preserves_existing(void)
{
    testConfig->m_wifiPassword = "StoredWifiPassword";
    testConfig->m_mqttUser = "storedUser";
    testConfig->m_mqttPassword = "StoredMqttPassword";
    testConfig->m_dummyMode = true;

    std::map<std::string, std::string> params;
    params["wifi_ssid"] = "UpdatedSsid";

    WebUiHelper::applyConfigFormParams(params, *testConfig);

    TEST_ASSERT_EQUAL_STRING("UpdatedSsid", testConfig->m_wifiSsid.c_str());
    TEST_ASSERT_EQUAL_STRING("StoredWifiPassword", testConfig->m_wifiPassword.c_str());
    TEST_ASSERT_EQUAL_STRING("storedUser", testConfig->m_mqttUser.c_str());
    TEST_ASSERT_EQUAL_STRING("StoredMqttPassword", testConfig->m_mqttPassword.c_str());
    TEST_ASSERT_FALSE(testConfig->m_dummyMode);
}

void test_escape_json_special_characters(void)
{
    TEST_ASSERT_EQUAL_STRING("", WebUiHelper::escapeJson("").c_str());
    TEST_ASSERT_EQUAL_STRING("Simple123", WebUiHelper::escapeJson("Simple123").c_str());
    TEST_ASSERT_EQUAL_STRING("a\\\"b\\\\c", WebUiHelper::escapeJson("a\"b\\c").c_str());
    TEST_ASSERT_EQUAL_STRING("\\b\\f\\n\\r\\t", WebUiHelper::escapeJson("\b\f\n\r\t").c_str());
    TEST_ASSERT_EQUAL_STRING("\\u003c/script\\u003e", WebUiHelper::escapeJson("</script>").c_str());

    std::string ctrlStr(1, '\x01');
    TEST_ASSERT_EQUAL_STRING("\\u0001", WebUiHelper::escapeJson(ctrlStr).c_str());
}

void test_format_boot_id(void)
{
    TEST_ASSERT_EQUAL_STRING("00000000", WebUiHelper::formatBootId(0x00000000u).c_str());
    TEST_ASSERT_EQUAL_STRING("0000abcd", WebUiHelper::formatBootId(0x0000abcdu).c_str());
    TEST_ASSERT_EQUAL_STRING("deadbeef", WebUiHelper::formatBootId(0xdeadbeefu).c_str());
}

void test_ota_state_to_string(void)
{
    TEST_ASSERT_EQUAL_STRING("idle", WebUiHelper::otaStateToString(WebUiHelper::OtaState::Idle).c_str());
    TEST_ASSERT_EQUAL_STRING("updating", WebUiHelper::otaStateToString(WebUiHelper::OtaState::Updating).c_str());
    TEST_ASSERT_EQUAL_STRING("rebooting", WebUiHelper::otaStateToString(WebUiHelper::OtaState::Rebooting).c_str());
    TEST_ASSERT_EQUAL_STRING("failed", WebUiHelper::otaStateToString(WebUiHelper::OtaState::Failed).c_str());
    TEST_ASSERT_EQUAL_STRING("unknown", WebUiHelper::otaStateToString(static_cast<WebUiHelper::OtaState>(99)).c_str());
}

void test_build_status_json(void)
{
    TEST_ASSERT_EQUAL_STRING(
        "{\"bootId\":\"1a2b3c4d\",\"otaState\":\"idle\",\"otaProgress\":0}",
        WebUiHelper::buildStatusJson("1a2b3c4d", WebUiHelper::OtaState::Idle).c_str());

    TEST_ASSERT_EQUAL_STRING(
        "{\"bootId\":\"1a2b3c4d\",\"otaState\":\"updating\",\"otaProgress\":42}",
        WebUiHelper::buildStatusJson("1a2b3c4d", WebUiHelper::OtaState::Updating, "", 42).c_str());

    TEST_ASSERT_EQUAL_STRING(
        "{\"bootId\":\"1a2b3c4d\",\"otaState\":\"rebooting\",\"otaProgress\":100}",
        WebUiHelper::buildStatusJson("1a2b3c4d", WebUiHelper::OtaState::Rebooting, "", 100).c_str());

    TEST_ASSERT_EQUAL_STRING(
        "{\"bootId\":\"1a2b3c4d\",\"otaState\":\"failed\",\"otaProgress\":35,\"otaError\":\"ESP_ERR_HTTP_CONNECT\"}",
        WebUiHelper::buildStatusJson("1a2b3c4d", WebUiHelper::OtaState::Failed, "ESP_ERR_HTTP_CONNECT", 35).c_str());

    TEST_ASSERT_EQUAL_STRING(
        "{\"bootId\":\"id\\\"1\",\"otaState\":\"failed\",\"otaProgress\":0,\"otaError\":\"bad\\n\\u003cimg\\u003e\"}",
        WebUiHelper::buildStatusJson("id\"1", WebUiHelper::OtaState::Failed, "bad\n<img>", -15).c_str());

    TEST_ASSERT_EQUAL_STRING(
        "{\"bootId\":\"1a2b3c4d\",\"otaState\":\"updating\",\"otaProgress\":100}",
        WebUiHelper::buildStatusJson("1a2b3c4d", WebUiHelper::OtaState::Updating, "", 250).c_str());
}

void test_build_config_json_all_fields_and_types(void)
{
    testConfig->m_wifiSsid = "MyHomeWifi";
    testConfig->m_wifiPassword = "WifiSecretValue987";
    testConfig->m_mqttServer = "192.168.1.50";
    testConfig->m_mqttPort = 1884;
    testConfig->m_mqttUser = "ha_user";
    testConfig->m_mqttPassword = "MqttSecretValue654";
    testConfig->m_mqttTopic = "heat/t550/state";
    testConfig->m_readIntervalSeconds = 900;
    testConfig->m_dummyMode = true;
    testConfig->m_githubRepo = "ExampleOrg/HeatGateway";
    testConfig->m_githubAutoCheck = true;
    testConfig->m_githubAutoUpdate = false;
    testConfig->m_githubIncludePrerelease = true;
    testConfig->m_githubIncludeNightly = false;

    std::string json = WebUiHelper::buildConfigJson(
        *testConfig,
        "v2.1.0",
        "Dec 05 2026 12:34:56",
        "ota_1",
        "firmware-esp32-c3.bin",
        "deadbeef");

    cJSON *root = cJSON_Parse(json.c_str());
    TEST_ASSERT_NOT_NULL(root);

    TEST_ASSERT_EQUAL_STRING("v2.1.0", cJSON_GetObjectItem(root, "version")->valuestring);
    TEST_ASSERT_EQUAL_STRING("Dec 05 2026 12:34:56", cJSON_GetObjectItem(root, "buildInfo")->valuestring);
    TEST_ASSERT_EQUAL_STRING("ota_1", cJSON_GetObjectItem(root, "runningSlot")->valuestring);
    TEST_ASSERT_EQUAL_STRING("firmware-esp32-c3.bin", cJSON_GetObjectItem(root, "targetBin")->valuestring);
    TEST_ASSERT_EQUAL_STRING("deadbeef", cJSON_GetObjectItem(root, "bootId")->valuestring);
    TEST_ASSERT_EQUAL_STRING("MyHomeWifi", cJSON_GetObjectItem(root, "wifiSsid")->valuestring);
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(root, "wifiPasswordSet")));
    TEST_ASSERT_EQUAL_STRING("192.168.1.50", cJSON_GetObjectItem(root, "mqttServer")->valuestring);
    TEST_ASSERT_EQUAL_INT(1884, cJSON_GetObjectItem(root, "mqttPort")->valueint);
    TEST_ASSERT_EQUAL_STRING("ha_user", cJSON_GetObjectItem(root, "mqttUser")->valuestring);
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(root, "mqttPasswordSet")));
    TEST_ASSERT_EQUAL_STRING("heat/t550/state", cJSON_GetObjectItem(root, "mqttTopic")->valuestring);
    TEST_ASSERT_EQUAL_INT(900, cJSON_GetObjectItem(root, "readIntervalSeconds")->valueint);
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(root, "dummyMode")));
    TEST_ASSERT_EQUAL_STRING("ExampleOrg/HeatGateway", cJSON_GetObjectItem(root, "githubRepo")->valuestring);
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(root, "githubAutoCheck")));
    TEST_ASSERT_TRUE(cJSON_IsFalse(cJSON_GetObjectItem(root, "githubAutoUpdate")));
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(root, "githubIncludePrerelease")));
    TEST_ASSERT_TRUE(cJSON_IsFalse(cJSON_GetObjectItem(root, "githubIncludeNightly")));

    cJSON_Delete(root);
}

void test_build_config_json_never_exposes_passwords(void)
{
    testConfig->m_wifiSsid = "MyHomeWifi";
    testConfig->m_wifiPassword = "UniqueWifiSecretValue987";
    testConfig->m_mqttUser = "ha_user";
    testConfig->m_mqttPassword = "UniqueMqttSecretValue654";

    std::string jsonWithPasswords = WebUiHelper::buildConfigJson(
        *testConfig, "v1.5.0", "2026-01-01 12:00:00", "ota_0", "firmware-esp32-c3.bin", "1234abcd");

    TEST_ASSERT_TRUE(jsonWithPasswords.find("UniqueWifiSecretValue987") == std::string::npos);
    TEST_ASSERT_TRUE(jsonWithPasswords.find("UniqueMqttSecretValue654") == std::string::npos);

    cJSON *rootWithPasswords = cJSON_Parse(jsonWithPasswords.c_str());
    TEST_ASSERT_NOT_NULL(rootWithPasswords);
    TEST_ASSERT_NULL(cJSON_GetObjectItem(rootWithPasswords, "wifiPassword"));
    TEST_ASSERT_NULL(cJSON_GetObjectItem(rootWithPasswords, "mqttPassword"));
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(rootWithPasswords, "wifiPasswordSet")));
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(rootWithPasswords, "mqttPasswordSet")));
    cJSON_Delete(rootWithPasswords);

    testConfig->m_wifiPassword = "";
    testConfig->m_mqttPassword = "";

    std::string jsonWithoutPasswords = WebUiHelper::buildConfigJson(
        *testConfig, "v1.5.0", "2026-01-01 12:00:00", "ota_0", "firmware-esp32-c3.bin", "1234abcd");

    cJSON *rootWithoutPasswords = cJSON_Parse(jsonWithoutPasswords.c_str());
    TEST_ASSERT_NOT_NULL(rootWithoutPasswords);
    TEST_ASSERT_TRUE(cJSON_IsFalse(cJSON_GetObjectItem(rootWithoutPasswords, "wifiPasswordSet")));
    TEST_ASSERT_TRUE(cJSON_IsFalse(cJSON_GetObjectItem(rootWithoutPasswords, "mqttPasswordSet")));
    cJSON_Delete(rootWithoutPasswords);
}

void test_build_config_json_escapes_special_characters(void)
{
    testConfig->m_wifiSsid = "Bob's \"WiFi\" \\ <Home>\nLine2";
    testConfig->m_mqttServer = "broker\"host\\1\t";
    testConfig->m_mqttUser = "user\"\\<>";
    testConfig->m_mqttTopic = "heat/t550\"&<state>\r";
    testConfig->m_githubRepo = "Owner\"s/Repo\\Name";
    testConfig->m_dummyMode = false;
    testConfig->m_githubAutoCheck = false;
    testConfig->m_githubAutoUpdate = true;
    testConfig->m_githubIncludePrerelease = false;
    testConfig->m_githubIncludeNightly = true;

    std::string json = WebUiHelper::buildConfigJson(
        *testConfig,
        "v1.5.0\"rc1",
        "2026-01-01\\12:00",
        "ota_0<slot>",
        "firmware-\"c3\".bin",
        "id\"</script>");

    // Script tag closing sequence must remain escaped in raw JSON
    TEST_ASSERT_TRUE(json.find("</script>") == std::string::npos);

    cJSON *root = cJSON_Parse(json.c_str());
    TEST_ASSERT_NOT_NULL(root);

    TEST_ASSERT_EQUAL_STRING(testConfig->m_wifiSsid.c_str(), cJSON_GetObjectItem(root, "wifiSsid")->valuestring);
    TEST_ASSERT_EQUAL_STRING(testConfig->m_mqttServer.c_str(), cJSON_GetObjectItem(root, "mqttServer")->valuestring);
    TEST_ASSERT_EQUAL_STRING(testConfig->m_mqttUser.c_str(), cJSON_GetObjectItem(root, "mqttUser")->valuestring);
    TEST_ASSERT_EQUAL_STRING(testConfig->m_mqttTopic.c_str(), cJSON_GetObjectItem(root, "mqttTopic")->valuestring);
    TEST_ASSERT_EQUAL_STRING(testConfig->m_githubRepo.c_str(), cJSON_GetObjectItem(root, "githubRepo")->valuestring);
    TEST_ASSERT_EQUAL_STRING("v1.5.0\"rc1", cJSON_GetObjectItem(root, "version")->valuestring);
    TEST_ASSERT_EQUAL_STRING("2026-01-01\\12:00", cJSON_GetObjectItem(root, "buildInfo")->valuestring);
    TEST_ASSERT_EQUAL_STRING("ota_0<slot>", cJSON_GetObjectItem(root, "runningSlot")->valuestring);
    TEST_ASSERT_EQUAL_STRING("firmware-\"c3\".bin", cJSON_GetObjectItem(root, "targetBin")->valuestring);
    TEST_ASSERT_EQUAL_STRING("id\"</script>", cJSON_GetObjectItem(root, "bootId")->valuestring);
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(root, "githubAutoUpdate")));
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(root, "githubIncludeNightly")));

    cJSON_Delete(root);
}

void test_web_assets_exist_and_use_consistent_english_ui(void)
{
    std::string html = readTextFile("web/index.html");
    std::string css = readTextFile("web/style.css");
    std::string js = readTextFile("web/app.js");

    // Verify HTML links standalone assets and provides all sections + inline status view
    TEST_ASSERT_TRUE(html.find("href=\"/style.css\"") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("src=\"/app.js\"") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("id=\"mainView\"") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("id=\"statusView\"") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("id=\"otaProgressBar\"") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("id=\"otaProgressText\"") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("id=\"rebootSpinner\"") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Automatically check for updates") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Automatically install updates") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Include prereleases") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Include nightlies") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Save Repo Settings") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Check for Updates") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Selected Firmware URL") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Start Manual Pull Update") != std::string::npos);

    // Verify CSS contains spinner and progress bar styles
    TEST_ASSERT_TRUE(css.find(".spinner") != std::string::npos);
    TEST_ASSERT_TRUE(css.find(".progress-track") != std::string::npos);
    TEST_ASSERT_TRUE(css.find(".progress-fill") != std::string::npos);

    // Verify JS uses all backend endpoints, validation rules, and progress/polling logic
    TEST_ASSERT_TRUE(js.find("/api/config") != std::string::npos);
    TEST_ASSERT_TRUE(js.find("/status?_=") != std::string::npos);
    TEST_ASSERT_TRUE(js.find("'/save'") != std::string::npos);
    TEST_ASSERT_TRUE(js.find("'/update'") != std::string::npos);
    TEST_ASSERT_TRUE(js.find("'/pull_update'") != std::string::npos);
    TEST_ASSERT_TRUE(js.find("'/save_repo'") != std::string::npos);
    TEST_ASSERT_TRUE(js.find("Saved (leave empty to keep)") != std::string::npos);
    TEST_ASSERT_TRUE(js.find("Not set") != std::string::npos);
    TEST_ASSERT_TRUE(js.find("is a factory.bin image and must not be flashed via OTA!") != std::string::npos);
    TEST_ASSERT_TRUE(js.find("exceeds the OTA partition limit (max. 1.5 MB)!") != std::string::npos);
    TEST_ASSERT_TRUE(js.find("xhr.upload.onprogress") != std::string::npos);
    TEST_ASSERT_TRUE(js.find("window.location.replace('/')") != std::string::npos);

    // Ensure no legacy German UI strings remain across web assets
    std::string combined = html + "\n" + js;
    const char *forbiddenGermanStrings[] = {
        "Automatisch",
        "Prerelease einschließen",
        "Nightlys einschließen",
        "Repo speichern",
        "Auf Updates prüfen",
        "Ausgewählte Firmware-URL",
        "Pull Update manuell starten",
        "Fehler:",
        "Fehler beim Speichern",
        "Repository-Einstellungen gespeichert",
        "Bitte gib ein Repository an",
        "Prüfe GitHub Releases",
        "Kein passendes Release",
        "Gefunden:",
        "Neues Update verfügbar",
        "aktualisieren",
        "Firmware ist bereits aktuell",
        "Update-Prüfung"
    };

    for (const char *germanStr : forbiddenGermanStrings)
    {
        TEST_ASSERT_TRUE_MESSAGE(combined.find(germanStr) == std::string::npos, germanStr);
    }
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();
    RUN_TEST(test_url_decode_and_parse_form_body);
    RUN_TEST(test_apply_config_preserves_passwords_on_empty_submit);
    RUN_TEST(test_apply_config_updates_passwords_when_non_empty);
    RUN_TEST(test_apply_config_clears_mqtt_password_when_mqtt_user_empty);
    RUN_TEST(test_apply_config_missing_password_keys_preserves_existing);
    RUN_TEST(test_escape_json_special_characters);
    RUN_TEST(test_format_boot_id);
    RUN_TEST(test_ota_state_to_string);
    RUN_TEST(test_build_status_json);
    RUN_TEST(test_build_config_json_all_fields_and_types);
    RUN_TEST(test_build_config_json_never_exposes_passwords);
    RUN_TEST(test_build_config_json_escapes_special_characters);
    RUN_TEST(test_web_assets_exist_and_use_consistent_english_ui);
    return UNITY_END();
}
