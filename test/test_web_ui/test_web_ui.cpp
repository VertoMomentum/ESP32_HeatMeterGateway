#include <unity.h>
#include <map>
#include <string>

#include "ConfigManager.h"
#include "WebUiHelper.h"

// Include implementation under test
#include "WebUiHelper.cpp"

static ConfigManager *testConfig = nullptr;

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

void test_escape_html_special_characters(void)
{
    TEST_ASSERT_EQUAL_STRING("", WebUiHelper::escapeHtml("").c_str());
    TEST_ASSERT_EQUAL_STRING("SimpleText123", WebUiHelper::escapeHtml("SimpleText123").c_str());
    TEST_ASSERT_EQUAL_STRING("A &amp; B", WebUiHelper::escapeHtml("A & B").c_str());
    TEST_ASSERT_EQUAL_STRING("&lt;script&gt;", WebUiHelper::escapeHtml("<script>").c_str());
    TEST_ASSERT_EQUAL_STRING("He said &quot;hi&quot;", WebUiHelper::escapeHtml("He said \"hi\"").c_str());
    TEST_ASSERT_EQUAL_STRING("O&#39;Reilly", WebUiHelper::escapeHtml("O'Reilly").c_str());
    TEST_ASSERT_EQUAL_STRING(
        "&#39;&quot;&amp;&lt;&gt;",
        WebUiHelper::escapeHtml("'\"&<>").c_str());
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

void test_password_placeholder_states(void)
{
    TEST_ASSERT_EQUAL_STRING("Not set", WebUiHelper::getPasswordPlaceholder("").c_str());
    TEST_ASSERT_EQUAL_STRING("Saved (leave empty to keep)", WebUiHelper::getPasswordPlaceholder("secret").c_str());
}

void test_root_html_never_exposes_passwords(void)
{
    testConfig->m_wifiSsid = "MyHomeWifi";
    testConfig->m_wifiPassword = "UniqueWifiSecretValue987";
    testConfig->m_mqttServer = "192.168.1.50";
    testConfig->m_mqttUser = "ha_user";
    testConfig->m_mqttPassword = "UniqueMqttSecretValue654";

    std::string html = WebUiHelper::buildRootHtml(
        *testConfig, "v1.5.0", "2026-01-01 12:00:00", "ota_0", "firmware-esp32-c3.bin");

    TEST_ASSERT_TRUE(html.find("UniqueWifiSecretValue987") == std::string::npos);
    TEST_ASSERT_TRUE(html.find("UniqueMqttSecretValue654") == std::string::npos);
    TEST_ASSERT_TRUE(
        html.find("<input type='password' name='wifi_pass' placeholder='Saved (leave empty to keep)'>") !=
        std::string::npos);
    TEST_ASSERT_TRUE(
        html.find("<input type='password' name='mqtt_pass' placeholder='Saved (leave empty to keep)'>") !=
        std::string::npos);
}

void test_root_html_placeholders_when_passwords_empty(void)
{
    testConfig->m_wifiPassword = "";
    testConfig->m_mqttPassword = "";

    std::string html = WebUiHelper::buildRootHtml(
        *testConfig, "v1.5.0", "2026-01-01 12:00:00", "ota_0", "firmware-esp32-c3.bin");

    TEST_ASSERT_TRUE(
        html.find("<input type='password' name='wifi_pass' placeholder='Not set'>") != std::string::npos);
    TEST_ASSERT_TRUE(
        html.find("<input type='password' name='mqtt_pass' placeholder='Not set'>") != std::string::npos);
}

void test_root_html_escapes_config_attributes(void)
{
    testConfig->m_wifiSsid = "Bob's & \"Alice\" <WiFi>";
    testConfig->m_mqttServer = "broker'host&1";
    testConfig->m_mqttUser = "user'\"<>";
    testConfig->m_mqttTopic = "heat/t550'&<state>";
    testConfig->m_githubRepo = "Owner's/Repo&Name";
    testConfig->m_dummyMode = true;
    testConfig->m_githubAutoCheck = true;
    testConfig->m_githubAutoUpdate = true;
    testConfig->m_githubIncludePrerelease = true;
    testConfig->m_githubIncludeNightly = true;

    std::string html = WebUiHelper::buildRootHtml(
        *testConfig, "v1.5.0", "2026-01-01 12:00:00", "ota_0", "firmware-esp32-c3.bin");

    TEST_ASSERT_TRUE(
        html.find("name='wifi_ssid' value='Bob&#39;s &amp; &quot;Alice&quot; &lt;WiFi&gt;'") != std::string::npos);
    TEST_ASSERT_TRUE(
        html.find("name='mqtt_server' value='broker&#39;host&amp;1'") != std::string::npos);
    TEST_ASSERT_TRUE(
        html.find("name='mqtt_user' value='user&#39;&quot;&lt;&gt;'") != std::string::npos);
    TEST_ASSERT_TRUE(
        html.find("name='mqtt_topic' value='heat/t550&#39;&amp;&lt;state&gt;'") != std::string::npos);
    TEST_ASSERT_TRUE(
        html.find("name='gh_repo' value='Owner&#39;s/Repo&amp;Name'") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("name='dummy_mode' value='1' checked>") != std::string::npos);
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

void test_build_reboot_html_for_config_save(void)
{
    std::string html = WebUiHelper::buildRebootHtml(
        "Saved",
        "Configuration Saved!",
        "Restarting ESP... Waiting for device to come back online.",
        "a1b2c3d4",
        false);

    TEST_ASSERT_TRUE(html.find("<title>Saved</title>") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("<h2>Configuration Saved!</h2>") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Restarting ESP... Waiting for device to come back online.") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("id='rebootSpinner'") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("id='rebootStatus'") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("id='rebootHint'") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("id='otaProgressWrap'") == std::string::npos);
    TEST_ASSERT_TRUE(html.find("href='/'") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("/status?_=") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("window.location.replace('/')") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("startRebootPolling(\"a1b2c3d4\", false);") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("If you changed Wi-Fi settings") != std::string::npos);
}

void test_build_reboot_html_for_pull_update(void)
{
    std::string html = WebUiHelper::buildRebootHtml(
        "Updating",
        "Pull Update Started!",
        "Downloading and flashing firmware in the background...",
        "deadbeef",
        true);

    TEST_ASSERT_TRUE(html.find("<title>Updating</title>") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("<h2>Pull Update Started!</h2>") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Check Telnet log for real-time progress.") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("id='otaProgressWrap'") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("id='otaProgressBar'") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("id='otaProgressText'") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("startRebootPolling(\"deadbeef\", true);") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("data.otaState === 'failed'") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("data.otaProgress") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Downloading and flashing firmware... ") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("setProgress(100, false);") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("xhr.status === 404") != std::string::npos);
}

void test_build_reboot_html_escapes_html_and_script_injection(void)
{
    std::string html = WebUiHelper::buildRebootHtml(
        "<title>Bad</title>",
        "<b>Heading</b>",
        "Msg & 'quote'",
        "\"</script><script>evil()",
        false);

    TEST_ASSERT_TRUE(html.find("&lt;title&gt;Bad&lt;/title&gt;") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("&lt;b&gt;Heading&lt;/b&gt;") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Msg &amp; &#39;quote&#39;") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("</script><script>evil()") == std::string::npos);
    TEST_ASSERT_TRUE(html.find("\\\"\\u003c/script\\u003e\\u003cscript\\u003eevil()") != std::string::npos);
}

void test_root_html_push_ota_uses_reboot_polling(void)
{
    std::string html = WebUiHelper::buildRootHtml(
        *testConfig, "v1.5.0", "2026-01-01 12:00:00", "ota_0", "firmware-esp32-c3.bin", "feed1234");

    TEST_ASSERT_TRUE(html.find("function startRebootPolling(initialBootId, isPullUpdate)") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("startRebootPolling(\"feed1234\", false);") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("window.location.replace('/')") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("setTimeout(function() { window.location.href = '/'; }, 5000);") == std::string::npos);
}

void test_root_html_push_ota_renders_progress_bar_and_upload_handler(void)
{
    std::string html = WebUiHelper::buildRootHtml(
        *testConfig, "v1.5.0", "2026-01-01 12:00:00", "ota_0", "firmware-esp32-c3.bin", "feed1234");

    TEST_ASSERT_TRUE(html.find(".progress-track") != std::string::npos);
    TEST_ASSERT_TRUE(html.find(".progress-fill") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("id='otaProgressBar'") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("id='otaProgressText'") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Uploading firmware... 0%") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("xhr.upload.onprogress") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("'Uploading firmware... ' + pct + '%'") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("xhr.onerror") != std::string::npos);
}

void test_root_html_uses_consistent_english_strings(void)
{
    std::string html = WebUiHelper::buildRootHtml(
        *testConfig, "v1.5.0", "2026-01-01 12:00:00", "ota_0", "firmware-esp32-c3.bin", "feed1234");

    // Verify expected English labels, buttons, and JavaScript status messages
    TEST_ASSERT_TRUE(html.find("Automatically check for updates") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Automatically install updates") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Include prereleases") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Include nightlies") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Save Repo Settings") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Check for Updates") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Selected Firmware URL") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Start Manual Pull Update") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("is a factory.bin image and must not be flashed via OTA!") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("exceeds the OTA partition limit (max. 1.5 MB)!") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Repository settings saved!") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Error saving repository settings.") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Please enter a repository.") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Checking GitHub releases for") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("No matching release found with") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("New update available!") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Update to ' + releaseVer + ' now") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Firmware is already up to date") != std::string::npos);
    TEST_ASSERT_TRUE(html.find("Update check failed:") != std::string::npos);

    // Ensure no legacy German UI strings remain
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
        TEST_ASSERT_TRUE_MESSAGE(html.find(germanStr) == std::string::npos, germanStr);
    }
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();
    RUN_TEST(test_escape_html_special_characters);
    RUN_TEST(test_url_decode_and_parse_form_body);
    RUN_TEST(test_password_placeholder_states);
    RUN_TEST(test_root_html_never_exposes_passwords);
    RUN_TEST(test_root_html_placeholders_when_passwords_empty);
    RUN_TEST(test_root_html_escapes_config_attributes);
    RUN_TEST(test_apply_config_preserves_passwords_on_empty_submit);
    RUN_TEST(test_apply_config_updates_passwords_when_non_empty);
    RUN_TEST(test_apply_config_clears_mqtt_password_when_mqtt_user_empty);
    RUN_TEST(test_apply_config_missing_password_keys_preserves_existing);
    RUN_TEST(test_escape_json_special_characters);
    RUN_TEST(test_format_boot_id);
    RUN_TEST(test_ota_state_to_string);
    RUN_TEST(test_build_status_json);
    RUN_TEST(test_build_reboot_html_for_config_save);
    RUN_TEST(test_build_reboot_html_for_pull_update);
    RUN_TEST(test_build_reboot_html_escapes_html_and_script_injection);
    RUN_TEST(test_root_html_push_ota_uses_reboot_polling);
    RUN_TEST(test_root_html_push_ota_renders_progress_bar_and_upload_handler);
    RUN_TEST(test_root_html_uses_consistent_english_strings);
    return UNITY_END();
}
