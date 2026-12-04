#pragma once

#include "esp_err.h"
#include <cstdint>

typedef struct
{
    const char *label;
    uint32_t size;
} esp_partition_t;

typedef enum
{
    ESP_OTA_IMG_NEW = 0x0U,
    ESP_OTA_IMG_PENDING_VERIFY = 0x1U,
    ESP_OTA_IMG_VALID = 0x2U,
    ESP_OTA_IMG_INVALID = 0x3U,
    ESP_OTA_IMG_ABORTED = 0x4U,
    ESP_OTA_IMG_UNDEFINED = 0xFFFFFFFFU
} esp_ota_img_states_t;

inline esp_partition_t g_mockRunningPartition = {"ota_0", 1572864};
inline const esp_partition_t *g_mockRunningPartitionPtr = &g_mockRunningPartition;
inline esp_err_t g_mockOtaGetStateResult = ESP_OK;
inline esp_ota_img_states_t g_mockOtaState = ESP_OTA_IMG_PENDING_VERIFY;
inline esp_err_t g_mockOtaMarkValidResult = ESP_OK;
inline int g_mockOtaGetRunningPartitionCalls = 0;
inline int g_mockOtaGetStateCalls = 0;
inline int g_mockOtaMarkValidCalls = 0;

inline void resetMockOta()
{
    g_mockRunningPartition = {"ota_0", 1572864};
    g_mockRunningPartitionPtr = &g_mockRunningPartition;
    g_mockOtaGetStateResult = ESP_OK;
    g_mockOtaState = ESP_OTA_IMG_PENDING_VERIFY;
    g_mockOtaMarkValidResult = ESP_OK;
    g_mockOtaGetRunningPartitionCalls = 0;
    g_mockOtaGetStateCalls = 0;
    g_mockOtaMarkValidCalls = 0;
}

inline const esp_partition_t *esp_ota_get_running_partition(void)
{
    g_mockOtaGetRunningPartitionCalls++;
    return g_mockRunningPartitionPtr;
}

inline esp_err_t esp_ota_get_state_partition(const esp_partition_t *partition, esp_ota_img_states_t *otaState)
{
    g_mockOtaGetStateCalls++;
    if (partition == nullptr || otaState == nullptr)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (g_mockOtaGetStateResult != ESP_OK)
    {
        return g_mockOtaGetStateResult;
    }
    *otaState = g_mockOtaState;
    return ESP_OK;
}

inline esp_err_t esp_ota_mark_app_valid_cancel_rollback(void)
{
    g_mockOtaMarkValidCalls++;
    if (g_mockOtaMarkValidResult == ESP_OK)
    {
        g_mockOtaState = ESP_OTA_IMG_VALID;
    }
    return g_mockOtaMarkValidResult;
}
