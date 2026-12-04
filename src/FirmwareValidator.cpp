#include "FirmwareValidator.h"
#include "esp_log.h"
#include "esp_ota_ops.h"

static const char *TAG = "FirmwareValidator";

std::atomic<bool> FirmwareValidator::s_isConfirmed(false);

bool FirmwareValidator::shouldConfirmFallback(
    bool isFirmwareConfirmed,
    uint32_t uptimeSeconds,
    bool isWifiConnected,
    bool isApModeActive)
{
    if (isFirmwareConfirmed)
    {
        return false;
    }

    if (uptimeSeconds < kFallbackConfirmDelaySeconds)
    {
        return false;
    }

    return isWifiConnected || isApModeActive;
}

bool FirmwareValidator::confirmRunningFirmware()
{
    if (s_isConfirmed.load())
    {
        return true;
    }

    const esp_partition_t *runningPartition = esp_ota_get_running_partition();
    if (runningPartition == nullptr)
    {
        ESP_LOGW(TAG, "Unable to determine running partition for OTA confirmation");
        return false;
    }

    esp_ota_img_states_t otaState = ESP_OTA_IMG_UNDEFINED;
    esp_err_t stateErr = esp_ota_get_state_partition(runningPartition, &otaState);
    if (stateErr == ESP_OK)
    {
        if (otaState == ESP_OTA_IMG_PENDING_VERIFY)
        {
            esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
            if (err == ESP_OK)
            {
                ESP_LOGI(TAG, "Running firmware confirmed valid. Rollback cancelled.");
                s_isConfirmed.store(true);
                return true;
            }

            ESP_LOGW(TAG, "Failed to confirm firmware: %s", esp_err_to_name(err));
            return false;
        }

        s_isConfirmed.store(true);
        return true;
    }

    if (stateErr == ESP_ERR_NOT_SUPPORTED || stateErr == ESP_ERR_NOT_FOUND)
    {
        s_isConfirmed.store(true);
        return true;
    }

    ESP_LOGW(TAG, "Failed to query OTA partition state: %s", esp_err_to_name(stateErr));
    return false;
}

#ifdef UNIT_TEST
void FirmwareValidator::resetStateForTest()
{
    s_isConfirmed.store(false);
}
#endif
