#pragma once

#include <atomic>
#include <cstdint>

class FirmwareValidator
{
private:
    static std::atomic<bool> s_isConfirmed;

public:
    static constexpr uint32_t kFallbackConfirmDelaySeconds = 30;

    static bool shouldConfirmFallback(
        bool isFirmwareConfirmed,
        uint32_t uptimeSeconds,
        bool isWifiConnected,
        bool isApModeActive);

    static bool confirmRunningFirmware();

#ifdef UNIT_TEST
    static void resetStateForTest();
#endif
};
