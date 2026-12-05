#include <unity.h>
#include <string>

#include "PullOtaHelper.h"

// Include implementation under test
#include "PullOtaHelper.cpp"

void setUp(void)
{
}

void tearDown(void)
{
}

void test_configuration_constants(void)
{
    TEST_ASSERT_GREATER_OR_EQUAL_INT(2048, PullOtaHelper::kHttpTxBufferSize);
    TEST_ASSERT_EQUAL_INT(4096, PullOtaHelper::kHttpRxBufferSize);
    TEST_ASSERT_EQUAL_INT(30000, PullOtaHelper::kHttpTimeoutMs);
    TEST_ASSERT_EQUAL_UINT32(4, PullOtaHelper::kTaskPriority);
    TEST_ASSERT_EQUAL_UINT32(10, PullOtaHelper::kChunkYieldDelayMs);
    TEST_ASSERT_EQUAL_INT(10, PullOtaHelper::kProgressStepPercent);
    TEST_ASSERT_EQUAL_INT(65536, PullOtaHelper::kUnknownSizeStepBytes);
}

void test_calculate_progress_percent_valid_and_edge_cases(void)
{
    TEST_ASSERT_EQUAL_INT(0, PullOtaHelper::calculateProgressPercent(0, 1000000));
    TEST_ASSERT_EQUAL_INT(10, PullOtaHelper::calculateProgressPercent(100000, 1000000));
    TEST_ASSERT_EQUAL_INT(50, PullOtaHelper::calculateProgressPercent(500000, 1000000));
    TEST_ASSERT_EQUAL_INT(100, PullOtaHelper::calculateProgressPercent(1000000, 1000000));

    // Clamp over-100% reads
    TEST_ASSERT_EQUAL_INT(100, PullOtaHelper::calculateProgressPercent(1200000, 1000000));

    // Large sizes must not overflow 32-bit signed multiplication (bytesRead * 100)
    TEST_ASSERT_EQUAL_INT(50, PullOtaHelper::calculateProgressPercent(50000000, 100000000));

    // Invalid / unknown total size or negative bytes read
    TEST_ASSERT_EQUAL_INT(-1, PullOtaHelper::calculateProgressPercent(1024, 0));
    TEST_ASSERT_EQUAL_INT(-1, PullOtaHelper::calculateProgressPercent(1024, -1));
    TEST_ASSERT_EQUAL_INT(-1, PullOtaHelper::calculateProgressPercent(-5, 1000));
}

void test_clamp_progress_percent(void)
{
    TEST_ASSERT_EQUAL_INT(0, PullOtaHelper::clampProgressPercent(-100));
    TEST_ASSERT_EQUAL_INT(0, PullOtaHelper::clampProgressPercent(-1));
    TEST_ASSERT_EQUAL_INT(0, PullOtaHelper::clampProgressPercent(0));
    TEST_ASSERT_EQUAL_INT(42, PullOtaHelper::clampProgressPercent(42));
    TEST_ASSERT_EQUAL_INT(100, PullOtaHelper::clampProgressPercent(100));
    TEST_ASSERT_EQUAL_INT(100, PullOtaHelper::clampProgressPercent(101));
    TEST_ASSERT_EQUAL_INT(100, PullOtaHelper::clampProgressPercent(500));
}

void test_progress_milestones_known_size(void)
{
    int lastStep = 0;
    const int total = 1000000;

    // Below 10% should not trigger
    TEST_ASSERT_FALSE(PullOtaHelper::shouldLogProgressMilestone(0, total, lastStep));
    TEST_ASSERT_FALSE(PullOtaHelper::shouldLogProgressMilestone(-10, total, lastStep));
    TEST_ASSERT_FALSE(PullOtaHelper::shouldLogProgressMilestone(99999, total, lastStep));
    TEST_ASSERT_EQUAL_INT(0, lastStep);

    // Crossing 10% triggers once
    TEST_ASSERT_TRUE(PullOtaHelper::shouldLogProgressMilestone(100000, total, lastStep));
    TEST_ASSERT_EQUAL_INT(10, lastStep);
    TEST_ASSERT_FALSE(PullOtaHelper::shouldLogProgressMilestone(150000, total, lastStep));
    TEST_ASSERT_FALSE(PullOtaHelper::shouldLogProgressMilestone(199999, total, lastStep));

    // Jumping directly to 35% reports milestone 30 and advances lastStep
    TEST_ASSERT_TRUE(PullOtaHelper::shouldLogProgressMilestone(350000, total, lastStep));
    TEST_ASSERT_EQUAL_INT(30, lastStep);
    TEST_ASSERT_FALSE(PullOtaHelper::shouldLogProgressMilestone(399999, total, lastStep));

    // Reaching 100% triggers once and does not duplicate on subsequent calls
    TEST_ASSERT_TRUE(PullOtaHelper::shouldLogProgressMilestone(1000000, total, lastStep));
    TEST_ASSERT_EQUAL_INT(100, lastStep);
    TEST_ASSERT_FALSE(PullOtaHelper::shouldLogProgressMilestone(1000000, total, lastStep));
}

void test_progress_milestones_unknown_size(void)
{
    int lastStep = 0;

    // Below 64KB should not trigger
    TEST_ASSERT_FALSE(PullOtaHelper::shouldLogProgressMilestone(0, -1, lastStep));
    TEST_ASSERT_FALSE(PullOtaHelper::shouldLogProgressMilestone(65535, -1, lastStep));
    TEST_ASSERT_EQUAL_INT(0, lastStep);

    // Crossing 64KB triggers once
    TEST_ASSERT_TRUE(PullOtaHelper::shouldLogProgressMilestone(65536, -1, lastStep));
    TEST_ASSERT_EQUAL_INT(1, lastStep);
    TEST_ASSERT_FALSE(PullOtaHelper::shouldLogProgressMilestone(100000, -1, lastStep));

    // Crossing 128KB triggers again
    TEST_ASSERT_TRUE(PullOtaHelper::shouldLogProgressMilestone(131072, 0, lastStep));
    TEST_ASSERT_EQUAL_INT(2, lastStep);
}

void test_extract_bounded_string(void)
{
    TEST_ASSERT_EQUAL_STRING("", PullOtaHelper::extractBoundedString(nullptr, 32).c_str());
    TEST_ASSERT_EQUAL_STRING("", PullOtaHelper::extractBoundedString("v1.5.0", 0).c_str());

    char normalBuf[32] = "v1.5.0-rc7";
    TEST_ASSERT_EQUAL_STRING("v1.5.0-rc7", PullOtaHelper::extractBoundedString(normalBuf, sizeof(normalBuf)).c_str());

    // Buffer completely filled with no null terminator must stop at maxLen
    char unterminated[4] = {'1', '.', '5', '0'};
    TEST_ASSERT_EQUAL_STRING("1.50", PullOtaHelper::extractBoundedString(unterminated, sizeof(unterminated)).c_str());
}

void test_format_messages(void)
{
    std::string startMsg = PullOtaHelper::formatStartMessage(
        "https://github.com/VertoMomentum/ESP32_HeatMeterGateway/releases/download/v1.5.0/firmware-esp32-c3.bin",
        184320);
    TEST_ASSERT_TRUE(startMsg.find("184320 bytes") != std::string::npos);
    TEST_ASSERT_TRUE(startMsg.find("firmware-esp32-c3.bin") != std::string::npos);
    TEST_ASSERT_TRUE(startMsg.find("\r\n") != std::string::npos);

    std::string imgKnown = PullOtaHelper::formatImageInfoMessage("v1.5.0", 950272);
    TEST_ASSERT_EQUAL_STRING("[OTA] Target firmware version: v1.5.0 (950272 bytes)\r\n", imgKnown.c_str());

    std::string imgUnknown = PullOtaHelper::formatImageInfoMessage("v1.5.0", -1);
    TEST_ASSERT_EQUAL_STRING("[OTA] Target firmware version: v1.5.0 (size unknown)\r\n", imgUnknown.c_str());

    std::string progKnown = PullOtaHelper::formatProgressMessage(500000, 1000000);
    TEST_ASSERT_EQUAL_STRING("[OTA] Download progress: 50% (500000/1000000 bytes)\r\n", progKnown.c_str());

    std::string progUnknown = PullOtaHelper::formatProgressMessage(131072, -1);
    TEST_ASSERT_EQUAL_STRING("[OTA] Downloaded 131072 bytes...\r\n", progUnknown.c_str());

    std::string errMsg = PullOtaHelper::formatStageErrorMessage("begin", "ESP_ERR_HTTP_CONNECT");
    TEST_ASSERT_EQUAL_STRING("[OTA] HTTPS OTA failed at stage 'begin': ESP_ERR_HTTP_CONNECT\r\n", errMsg.c_str());
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();
    RUN_TEST(test_configuration_constants);
    RUN_TEST(test_calculate_progress_percent_valid_and_edge_cases);
    RUN_TEST(test_clamp_progress_percent);
    RUN_TEST(test_progress_milestones_known_size);
    RUN_TEST(test_progress_milestones_unknown_size);
    RUN_TEST(test_extract_bounded_string);
    RUN_TEST(test_format_messages);
    return UNITY_END();
}
