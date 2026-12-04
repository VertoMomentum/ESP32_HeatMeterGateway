#include <unity.h>
#include <string>

// Include cJSON implementation for host test
#include "cJSON.c"

#include "UpdateCheckHelper.h"

// Include implementation under test
#include "UpdateCheckHelper.cpp"

void setUp(void)
{
}

void tearDown(void)
{
}

void test_auto_check_requires_enabled_wifi_and_mqtt(void)
{
    // Disabled
    TEST_ASSERT_FALSE(UpdateCheckHelper::shouldTriggerAutoUpdateCheck(false, true, true, false, 10, 0));

    // WiFi disconnected
    TEST_ASSERT_FALSE(UpdateCheckHelper::shouldTriggerAutoUpdateCheck(true, false, true, false, 10, 0));

    // MQTT disconnected (WiFi connected) - must wait for MQTT before triggering
    TEST_ASSERT_FALSE(UpdateCheckHelper::shouldTriggerAutoUpdateCheck(true, true, false, false, 10, 0));

    // Both WiFi and MQTT connected, initial check not yet run (even at uptime 0)
    TEST_ASSERT_TRUE(UpdateCheckHelper::shouldTriggerAutoUpdateCheck(true, true, true, false, 0, 0));
    TEST_ASSERT_TRUE(UpdateCheckHelper::shouldTriggerAutoUpdateCheck(true, true, true, false, 15, 0));
}

void test_auto_check_periodic_24h_interval(void)
{
    bool hasCheckedUpdates = false;
    uint32_t lastUpdateCheckSeconds = 0;

    // Initial check triggers at t=0 when WiFi and MQTT are ready
    TEST_ASSERT_TRUE(UpdateCheckHelper::shouldTriggerAutoUpdateCheck(
        true, true, true, hasCheckedUpdates, 0, lastUpdateCheckSeconds));
    hasCheckedUpdates = true;
    lastUpdateCheckSeconds = 0;

    // Immediate next tick at t=0 or t=5 must NOT re-trigger
    TEST_ASSERT_FALSE(UpdateCheckHelper::shouldTriggerAutoUpdateCheck(
        true, true, true, hasCheckedUpdates, 0, lastUpdateCheckSeconds));
    TEST_ASSERT_FALSE(UpdateCheckHelper::shouldTriggerAutoUpdateCheck(
        true, true, true, hasCheckedUpdates, 5, lastUpdateCheckSeconds));

    // Just before 24h boundary -> false
    TEST_ASSERT_FALSE(UpdateCheckHelper::shouldTriggerAutoUpdateCheck(
        true, true, true, hasCheckedUpdates, 86399, lastUpdateCheckSeconds));

    // Exactly at 24h boundary -> true when MQTT connected, false if MQTT disconnected
    TEST_ASSERT_FALSE(UpdateCheckHelper::shouldTriggerAutoUpdateCheck(
        true, true, false, hasCheckedUpdates, 86400, lastUpdateCheckSeconds));
    TEST_ASSERT_TRUE(UpdateCheckHelper::shouldTriggerAutoUpdateCheck(
        true, true, true, hasCheckedUpdates, 86400, lastUpdateCheckSeconds));

    // Subsequent 24h cycle from t=86400
    lastUpdateCheckSeconds = 86400;
    TEST_ASSERT_FALSE(UpdateCheckHelper::shouldTriggerAutoUpdateCheck(
        true, true, true, hasCheckedUpdates, 172799, lastUpdateCheckSeconds));
    TEST_ASSERT_TRUE(UpdateCheckHelper::shouldTriggerAutoUpdateCheck(
        true, true, true, hasCheckedUpdates, 172800, lastUpdateCheckSeconds));
}

void test_build_releases_api_url_selection(void)
{
    TEST_ASSERT_EQUAL_STRING("", UpdateCheckHelper::buildReleasesApiUrl("", false, false).c_str());

    // Stable only -> /releases/latest
    TEST_ASSERT_EQUAL_STRING(
        "https://api.github.com/repos/VertoMomentum/ESP32_HeatMeterGateway/releases/latest",
        UpdateCheckHelper::buildReleasesApiUrl("VertoMomentum/ESP32_HeatMeterGateway", false, false).c_str());

    // Prerelease or nightly enabled -> /releases?per_page=3
    TEST_ASSERT_EQUAL_STRING(
        "https://api.github.com/repos/VertoMomentum/ESP32_HeatMeterGateway/releases?per_page=3",
        UpdateCheckHelper::buildReleasesApiUrl("VertoMomentum/ESP32_HeatMeterGateway", true, false).c_str());
    TEST_ASSERT_EQUAL_STRING(
        "https://api.github.com/repos/VertoMomentum/ESP32_HeatMeterGateway/releases?per_page=3",
        UpdateCheckHelper::buildReleasesApiUrl("VertoMomentum/ESP32_HeatMeterGateway", false, true).c_str());
    TEST_ASSERT_EQUAL_STRING(
        "https://api.github.com/repos/VertoMomentum/ESP32_HeatMeterGateway/releases?per_page=3",
        UpdateCheckHelper::buildReleasesApiUrl("VertoMomentum/ESP32_HeatMeterGateway", true, true).c_str());
}

void test_parse_latest_single_object_release(void)
{
    const std::string json = R"({
        "draft": false,
        "prerelease": false,
        "tag_name": "v1.4.0",
        "name": "Release v1.4.0",
        "html_url": "https://github.com/VertoMomentum/ESP32_HeatMeterGateway/releases/tag/v1.4.0",
        "assets": [
            {
                "name": "firmware-esp32-s3.bin",
                "browser_download_url": "https://example.com/firmware-esp32-s3.bin"
            },
            {
                "name": "firmware-esp32-c3.bin",
                "browser_download_url": "https://example.com/firmware-esp32-c3.bin"
            }
        ]
    })";

    UpdateCheckHelper::ReleaseInfo info;
    bool parsed = UpdateCheckHelper::parseReleasesJson(json, "firmware-esp32-c3.bin", false, false, info);

    TEST_ASSERT_TRUE(parsed);
    TEST_ASSERT_EQUAL_STRING("v1.4.0", info.m_version.c_str());
    TEST_ASSERT_EQUAL_STRING("https://example.com/firmware-esp32-c3.bin", info.m_downloadUrl.c_str());
    TEST_ASSERT_EQUAL_STRING(
        "https://github.com/VertoMomentum/ESP32_HeatMeterGateway/releases/tag/v1.4.0",
        info.m_releaseUrl.c_str());
    TEST_ASSERT_EQUAL_STRING("Release v1.4.0", info.m_releaseTitle.c_str());
}

void test_parse_single_object_null_name_and_html_url(void)
{
    const std::string json = R"({
        "draft": false,
        "prerelease": false,
        "tag_name": "v1.4.1",
        "name": null,
        "html_url": null,
        "assets": [
            "not-an-object",
            {
                "name": "firmware-esp32-c3.bin",
                "browser_download_url": "https://example.com/v1.4.1-c3.bin"
            }
        ]
    })";

    UpdateCheckHelper::ReleaseInfo info;
    bool parsed = UpdateCheckHelper::parseReleasesJson(json, "firmware-esp32-c3.bin", false, false, info);

    TEST_ASSERT_TRUE(parsed);
    TEST_ASSERT_EQUAL_STRING("v1.4.1", info.m_version.c_str());
    TEST_ASSERT_EQUAL_STRING("https://example.com/v1.4.1-c3.bin", info.m_downloadUrl.c_str());
    TEST_ASSERT_EQUAL_STRING("", info.m_releaseUrl.c_str());
    TEST_ASSERT_EQUAL_STRING("v1.4.1", info.m_releaseTitle.c_str());
}

void test_parse_releases_array_filters_and_stale_state_regression(void)
{
    const std::string json = R"([
        {
            "draft": true,
            "prerelease": false,
            "tag_name": "v2.0.0-draft",
            "name": "Draft",
            "html_url": "https://example.com/draft",
            "assets": [
                {"name": "firmware-esp32-c3.bin", "browser_download_url": "https://example.com/draft.bin"}
            ]
        },
        {
            "draft": false,
            "prerelease": true,
            "tag_name": "nightly-20261204",
            "name": "nightly build",
            "html_url": "https://example.com/nightly",
            "assets": [
                {"name": "firmware-esp32-c3.bin", "browser_download_url": "https://example.com/nightly.bin"}
            ]
        },
        {
            "draft": false,
            "prerelease": true,
            "tag_name": "v1.5.0-rc1",
            "name": "Release Candidate 1",
            "html_url": "https://example.com/rc1",
            "assets": [
                {"name": "firmware-esp32-c3.bin", "browser_download_url": "https://example.com/rc1.bin"}
            ]
        },
        {
            "draft": false,
            "prerelease": false,
            "tag_name": "v1.4.0",
            "name": "Stable v1.4.0",
            "html_url": "https://example.com/stable",
            "assets": [
                {"name": "firmware-esp32-c3.bin", "browser_download_url": "https://example.com/stable.bin"}
            ]
        }
    ])";

    // Pre-populate info to simulate a second check with previously cached release info
    UpdateCheckHelper::ReleaseInfo info = {
        "v1.0.0-stale",
        "https://example.com/stale.bin",
        "https://example.com/stale",
        "Stale Release"
    };

    // Stable only: must skip draft (index 0), nightly (index 1), prerelease (index 2), and pick index 3
    TEST_ASSERT_TRUE(UpdateCheckHelper::parseReleasesJson(json, "firmware-esp32-c3.bin", false, false, info));
    TEST_ASSERT_EQUAL_STRING("v1.4.0", info.m_version.c_str());
    TEST_ASSERT_EQUAL_STRING("https://example.com/stable.bin", info.m_downloadUrl.c_str());

    // Prerelease enabled (nightly disabled): must skip draft & nightly, pick rc1
    TEST_ASSERT_TRUE(UpdateCheckHelper::parseReleasesJson(json, "firmware-esp32-c3.bin", true, false, info));
    TEST_ASSERT_EQUAL_STRING("v1.5.0-rc1", info.m_version.c_str());
    TEST_ASSERT_EQUAL_STRING("https://example.com/rc1.bin", info.m_downloadUrl.c_str());

    // Nightly enabled (prerelease disabled): must skip draft, pick nightly
    TEST_ASSERT_TRUE(UpdateCheckHelper::parseReleasesJson(json, "firmware-esp32-c3.bin", false, true, info));
    TEST_ASSERT_EQUAL_STRING("nightly-20261204", info.m_version.c_str());
    TEST_ASSERT_EQUAL_STRING("https://example.com/nightly.bin", info.m_downloadUrl.c_str());

    // Target binary not present: must clear stale info completely
    TEST_ASSERT_TRUE(UpdateCheckHelper::parseReleasesJson(json, "firmware-esp32-s3.bin", true, true, info));
    TEST_ASSERT_EQUAL_STRING("", info.m_version.c_str());
    TEST_ASSERT_EQUAL_STRING("", info.m_downloadUrl.c_str());
    TEST_ASSERT_EQUAL_STRING("", info.m_releaseUrl.c_str());
    TEST_ASSERT_EQUAL_STRING("", info.m_releaseTitle.c_str());
}

void test_parse_invalid_truncated_and_malformed_json(void)
{
    UpdateCheckHelper::ReleaseInfo info = {"v1.0.0", "url", "rel", "title"};

    // Empty and truncated JSON must return false and clear output
    TEST_ASSERT_FALSE(UpdateCheckHelper::parseReleasesJson("", "firmware-esp32-c3.bin", false, false, info));
    TEST_ASSERT_EQUAL_STRING("", info.m_version.c_str());

    const std::string truncatedJson = R"([{"tag_name":"v1.4.0","body":"truncated mid-str)";
    TEST_ASSERT_FALSE(UpdateCheckHelper::parseReleasesJson(truncatedJson, "firmware-esp32-c3.bin", false, false, info));

    // Valid JSON primitive (neither object nor array) must return false
    TEST_ASSERT_FALSE(UpdateCheckHelper::parseReleasesJson("\"unexpected\"", "firmware-esp32-c3.bin", false, false, info));

    // Array with non-object, missing tag_name, and missing assets must succeed gracefully with empty result
    const std::string malformedArray = R"([123, {"draft": false}, {"draft": false, "tag_name": "v1.0.0"}])";
    TEST_ASSERT_TRUE(UpdateCheckHelper::parseReleasesJson(malformedArray, "firmware-esp32-c3.bin", false, false, info));
    TEST_ASSERT_EQUAL_STRING("", info.m_version.c_str());
}

void test_constants(void)
{
    TEST_ASSERT_EQUAL_UINT32(86400, UpdateCheckHelper::kAutoCheckIntervalSeconds);
    TEST_ASSERT_EQUAL_UINT32(65536, static_cast<uint32_t>(UpdateCheckHelper::kMaxResponseBytes));
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();
    RUN_TEST(test_auto_check_requires_enabled_wifi_and_mqtt);
    RUN_TEST(test_auto_check_periodic_24h_interval);
    RUN_TEST(test_build_releases_api_url_selection);
    RUN_TEST(test_parse_latest_single_object_release);
    RUN_TEST(test_parse_single_object_null_name_and_html_url);
    RUN_TEST(test_parse_releases_array_filters_and_stale_state_regression);
    RUN_TEST(test_parse_invalid_truncated_and_malformed_json);
    RUN_TEST(test_constants);
    return UNITY_END();
}
