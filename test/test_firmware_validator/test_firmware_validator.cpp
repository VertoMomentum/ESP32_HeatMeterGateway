#include <unity.h>

#include "esp_ota_ops.h"
#include "FirmwareValidator.h"

// Include implementation under test
#include "FirmwareValidator.cpp"

void setUp(void)
{
    resetMockOta();
    FirmwareValidator::resetStateForTest();
}

void tearDown(void)
{
}

void test_fallback_blocked_before_30_seconds(void)
{
    TEST_ASSERT_FALSE(FirmwareValidator::shouldConfirmFallback(false, 0, true, false));
    TEST_ASSERT_FALSE(FirmwareValidator::shouldConfirmFallback(false, 29, true, false));
    TEST_ASSERT_FALSE(FirmwareValidator::shouldConfirmFallback(false, 29, false, true));
    TEST_ASSERT_FALSE(FirmwareValidator::shouldConfirmFallback(false, 29, true, true));
}

void test_fallback_blocked_without_wifi_or_softap(void)
{
    TEST_ASSERT_FALSE(FirmwareValidator::shouldConfirmFallback(false, 30, false, false));
    TEST_ASSERT_FALSE(FirmwareValidator::shouldConfirmFallback(false, 60, false, false));
    TEST_ASSERT_FALSE(FirmwareValidator::shouldConfirmFallback(false, 3600, false, false));
}

void test_fallback_allowed_with_wifi_or_softap_after_30_seconds(void)
{
    TEST_ASSERT_TRUE(FirmwareValidator::shouldConfirmFallback(false, 30, true, false));
    TEST_ASSERT_TRUE(FirmwareValidator::shouldConfirmFallback(false, 30, false, true));
    TEST_ASSERT_TRUE(FirmwareValidator::shouldConfirmFallback(false, 30, true, true));
    TEST_ASSERT_TRUE(FirmwareValidator::shouldConfirmFallback(false, 120, true, false));
}

void test_fallback_skipped_when_already_confirmed(void)
{
    TEST_ASSERT_FALSE(FirmwareValidator::shouldConfirmFallback(true, 30, true, false));
    TEST_ASSERT_FALSE(FirmwareValidator::shouldConfirmFallback(true, 60, false, true));
    TEST_ASSERT_FALSE(FirmwareValidator::shouldConfirmFallback(true, 120, true, true));
}

void test_confirm_pending_verify_cancels_rollback_once(void)
{
    g_mockOtaState = ESP_OTA_IMG_PENDING_VERIFY;

    TEST_ASSERT_TRUE(FirmwareValidator::confirmRunningFirmware());
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaGetRunningPartitionCalls);
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaGetStateCalls);
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaMarkValidCalls);

    // Subsequent calls must short-circuit without polling OTA partition state again
    TEST_ASSERT_TRUE(FirmwareValidator::confirmRunningFirmware());
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaGetRunningPartitionCalls);
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaGetStateCalls);
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaMarkValidCalls);
}

void test_confirm_already_valid_caches_without_marking(void)
{
    g_mockOtaState = ESP_OTA_IMG_VALID;

    TEST_ASSERT_TRUE(FirmwareValidator::confirmRunningFirmware());
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaGetStateCalls);
    TEST_ASSERT_EQUAL_INT(0, g_mockOtaMarkValidCalls);

    TEST_ASSERT_TRUE(FirmwareValidator::confirmRunningFirmware());
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaGetStateCalls);
    TEST_ASSERT_EQUAL_INT(0, g_mockOtaMarkValidCalls);
}

void test_confirm_retries_after_mark_valid_failure(void)
{
    g_mockOtaState = ESP_OTA_IMG_PENDING_VERIFY;
    g_mockOtaMarkValidResult = ESP_FAIL;

    TEST_ASSERT_FALSE(FirmwareValidator::confirmRunningFirmware());
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaMarkValidCalls);

    // Succeed on retry
    g_mockOtaMarkValidResult = ESP_OK;
    TEST_ASSERT_TRUE(FirmwareValidator::confirmRunningFirmware());
    TEST_ASSERT_EQUAL_INT(2, g_mockOtaMarkValidCalls);

    // Cached after retry succeeds
    TEST_ASSERT_TRUE(FirmwareValidator::confirmRunningFirmware());
    TEST_ASSERT_EQUAL_INT(2, g_mockOtaMarkValidCalls);
}

void test_confirm_non_ota_or_missing_otadata_stops_polling(void)
{
    g_mockOtaGetStateResult = ESP_ERR_NOT_SUPPORTED;
    TEST_ASSERT_TRUE(FirmwareValidator::confirmRunningFirmware());
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaGetStateCalls);
    TEST_ASSERT_TRUE(FirmwareValidator::confirmRunningFirmware());
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaGetStateCalls);

    resetMockOta();
    FirmwareValidator::resetStateForTest();

    g_mockOtaGetStateResult = ESP_ERR_NOT_FOUND;
    TEST_ASSERT_TRUE(FirmwareValidator::confirmRunningFirmware());
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaGetStateCalls);
    TEST_ASSERT_TRUE(FirmwareValidator::confirmRunningFirmware());
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaGetStateCalls);
}

void test_confirm_handles_null_partition_and_query_error(void)
{
    g_mockRunningPartitionPtr = nullptr;
    TEST_ASSERT_FALSE(FirmwareValidator::confirmRunningFirmware());
    TEST_ASSERT_EQUAL_INT(0, g_mockOtaGetStateCalls);

    resetMockOta();
    g_mockOtaGetStateResult = ESP_FAIL;
    TEST_ASSERT_FALSE(FirmwareValidator::confirmRunningFirmware());
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaGetStateCalls);
    TEST_ASSERT_EQUAL_INT(0, g_mockOtaMarkValidCalls);
}

void test_main_loop_fallback_sequence(void)
{
    bool isFirmwareConfirmed = false;

    // 25s with WiFi active -> too early
    if (FirmwareValidator::shouldConfirmFallback(isFirmwareConfirmed, 25, true, false))
    {
        isFirmwareConfirmed = FirmwareValidator::confirmRunningFirmware();
    }
    TEST_ASSERT_FALSE(isFirmwareConfirmed);
    TEST_ASSERT_EQUAL_INT(0, g_mockOtaMarkValidCalls);

    // 30s and 35s with neither WiFi nor SoftAP -> must not confirm
    if (FirmwareValidator::shouldConfirmFallback(isFirmwareConfirmed, 30, false, false))
    {
        isFirmwareConfirmed = FirmwareValidator::confirmRunningFirmware();
    }
    if (FirmwareValidator::shouldConfirmFallback(isFirmwareConfirmed, 35, false, false))
    {
        isFirmwareConfirmed = FirmwareValidator::confirmRunningFirmware();
    }
    TEST_ASSERT_FALSE(isFirmwareConfirmed);
    TEST_ASSERT_EQUAL_INT(0, g_mockOtaMarkValidCalls);

    // 40s with SoftAP active -> confirms once
    if (FirmwareValidator::shouldConfirmFallback(isFirmwareConfirmed, 40, false, true))
    {
        isFirmwareConfirmed = FirmwareValidator::confirmRunningFirmware();
    }
    TEST_ASSERT_TRUE(isFirmwareConfirmed);
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaMarkValidCalls);

    // 45s and 50s -> never called again
    if (FirmwareValidator::shouldConfirmFallback(isFirmwareConfirmed, 45, true, false))
    {
        isFirmwareConfirmed = FirmwareValidator::confirmRunningFirmware();
    }
    if (FirmwareValidator::shouldConfirmFallback(isFirmwareConfirmed, 50, true, false))
    {
        isFirmwareConfirmed = FirmwareValidator::confirmRunningFirmware();
    }
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaGetStateCalls);
    TEST_ASSERT_EQUAL_INT(1, g_mockOtaMarkValidCalls);
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();
    RUN_TEST(test_fallback_blocked_before_30_seconds);
    RUN_TEST(test_fallback_blocked_without_wifi_or_softap);
    RUN_TEST(test_fallback_allowed_with_wifi_or_softap_after_30_seconds);
    RUN_TEST(test_fallback_skipped_when_already_confirmed);
    RUN_TEST(test_confirm_pending_verify_cancels_rollback_once);
    RUN_TEST(test_confirm_already_valid_caches_without_marking);
    RUN_TEST(test_confirm_retries_after_mark_valid_failure);
    RUN_TEST(test_confirm_non_ota_or_missing_otadata_stops_polling);
    RUN_TEST(test_confirm_handles_null_partition_and_query_error);
    RUN_TEST(test_main_loop_fallback_sequence);
    return UNITY_END();
}
