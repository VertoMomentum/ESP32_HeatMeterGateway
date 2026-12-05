#include "sdkconfig.h"
#include "WebServer.h"
#include "WebUiHelper.h"
#include "ConfigManager.h"
#include "TelnetServer.h"
#include "MqttHandler.h"
#include "WifiManager.h"
#include "FirmwareValidator.h"
#include "UpdateCheckHelper.h"
#include "PullOtaHelper.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_random.h"
#include "esp_ota_ops.h"
#include "esp_http_client.h"
#include "esp_app_desc.h"
#include "esp_https_ota.h"
#include "esp_crt_bundle.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "cJSON.h"
#include <map>
#include <cstring>
#include <cstdlib>
#include <algorithm>

static const char *TAG = "WebServer";
extern ConfigManager configManager;
extern TelnetServer telnetServer;

// Embedded frontend assets linked via EMBED_TXTFILES in src/CMakeLists.txt
extern const uint8_t indexHtmlStart[] asm("_binary_index_html_start");
extern const uint8_t indexHtmlEnd[] asm("_binary_index_html_end");
extern const uint8_t styleCssStart[] asm("_binary_style_css_start");
extern const uint8_t styleCssEnd[] asm("_binary_style_css_end");
extern const uint8_t appJsStart[] asm("_binary_app_js_start");
extern const uint8_t appJsEnd[] asm("_binary_app_js_end");

std::string WebServer::pendingPullUrl = "";
std::string WebServer::s_latestFoundVersion = "";
std::string WebServer::s_latestDownloadUrl = "";
std::string WebServer::s_latestReleaseUrl = "";
std::string WebServer::s_latestReleaseTitle = "";
std::string WebServer::s_bootId = "";
std::atomic<bool> WebServer::s_isUpdateCheckRunning(false);
std::atomic<bool> WebServer::s_isPullUpdateRunning(false);
std::atomic<WebUiHelper::OtaState> WebServer::s_otaState(WebUiHelper::OtaState::Idle);
std::atomic<esp_err_t> WebServer::s_otaErrorCode(ESP_OK);
std::atomic<int> WebServer::s_otaProgress(0);

void WebServer::restartTask(void *pvParameters)
{
    vTaskDelay(pdMS_TO_TICKS(1000));
    ESP_LOGI(TAG, "Initiating graceful shutdown before reboot...");

    extern WebServer webServer;
    extern MqttHandler mqttHandler;
    extern WifiManager wifiManager;

    webServer.stop();
    mqttHandler.stop();
    wifiManager.stop();

    vTaskDelay(pdMS_TO_TICKS(200));
    ESP_LOGI(TAG, "Rebooting device now...");
    esp_restart();
}

esp_err_t WebServer::httpClientInitCb(esp_http_client_handle_t httpClient)
{
    esp_http_client_set_header(httpClient, "User-Agent", "ESP32-HeatMeterGateway");
    return ESP_OK;
}

#if defined(CONFIG_IDF_TARGET_ESP32S3)
static const char *TARGET_BIN_NAME = "firmware-esp32-s3.bin";
#else
static const char *TARGET_BIN_NAME = "firmware-esp32-c3.bin";
#endif

void WebServer::pullUpdateTask(void *pvParameters)
{
    (void)pvParameters;

    // Copy pendingPullUrl into local storage before starting HTTP client operations
    std::string url = pendingPullUrl;
    uint32_t freeHeap = esp_get_free_heap_size();
    extern MqttHandler mqttHandler;

    s_otaProgress.store(0);
    mqttHandler.sendUpdateProgress(0);

    ESP_LOGI(TAG, "Starting Pull-OTA (free heap: %lu bytes) for: %s",
             static_cast<unsigned long>(freeHeap), url.c_str());
    telnetServer.telnetPrint(PullOtaHelper::formatStartMessage(url, freeHeap));

    esp_http_client_config_t httpConfig = {};
    httpConfig.url = url.c_str();
    httpConfig.timeout_ms = PullOtaHelper::kHttpTimeoutMs;
    httpConfig.buffer_size = PullOtaHelper::kHttpRxBufferSize;
    httpConfig.buffer_size_tx = PullOtaHelper::kHttpTxBufferSize;
    httpConfig.crt_bundle_attach = esp_crt_bundle_attach;
    httpConfig.max_redirection_count = 5;
    httpConfig.keep_alive_enable = true;

    esp_https_ota_config_t otaConfig = {};
    otaConfig.http_config = &httpConfig;
    otaConfig.http_client_init_cb = &WebServer::httpClientInitCb;

    auto logStageError = [](const char *stage, esp_err_t err)
    {
        s_otaErrorCode.store(err);
        s_otaState.store(WebUiHelper::OtaState::Failed);
        extern MqttHandler mqttHandler;
        mqttHandler.sendUpdateProgress(-1);
        const char *errName = esp_err_to_name(err);
        ESP_LOGE(TAG, "HTTPS OTA failed at stage '%s': %s (0x%x)", stage, errName, err);
        telnetServer.telnetPrint(PullOtaHelper::formatStageErrorMessage(stage, errName));
    };

    esp_https_ota_handle_t otaHandle = nullptr;
    esp_err_t ret = esp_https_ota_begin(&otaConfig, &otaHandle);
    if (ret != ESP_OK || otaHandle == nullptr)
    {
        logStageError("begin", (ret != ESP_OK) ? ret : ESP_FAIL);
        s_isPullUpdateRunning.store(false);
        vTaskDelete(nullptr);
        return;
    }

    int totalImageSize = esp_https_ota_get_image_size(otaHandle);
    esp_app_desc_t newAppInfo = {};
    ret = esp_https_ota_get_img_desc(otaHandle, &newAppInfo);
    if (ret != ESP_OK)
    {
        logStageError("get_img_desc", ret);
        esp_https_ota_abort(otaHandle);
        s_isPullUpdateRunning.store(false);
        vTaskDelete(nullptr);
        return;
    }

    std::string targetVersion = PullOtaHelper::extractBoundedString(newAppInfo.version, sizeof(newAppInfo.version));
    if (s_latestFoundVersion.empty() && !targetVersion.empty())
    {
        mqttHandler.sendUpdateState(targetVersion, "", "", 0);
    }
    ESP_LOGI(TAG, "Pull-OTA target firmware version: %s (size: %d bytes)",
             targetVersion.c_str(), totalImageSize);
    telnetServer.telnetPrint(PullOtaHelper::formatImageInfoMessage(targetVersion, totalImageSize));

    int lastReportedStep = 0;
    while (true)
    {
        ret = esp_https_ota_perform(otaHandle);
        if (ret != ESP_ERR_HTTPS_OTA_IN_PROGRESS)
        {
            break;
        }

        int bytesRead = esp_https_ota_get_image_len_read(otaHandle);
        int progressPercent = PullOtaHelper::calculateProgressPercent(bytesRead, totalImageSize);
        if (progressPercent >= 0)
        {
            s_otaProgress.store(PullOtaHelper::clampProgressPercent(progressPercent));
        }
        if (PullOtaHelper::shouldLogProgressMilestone(bytesRead, totalImageSize, lastReportedStep))
        {
            std::string progressMsg = PullOtaHelper::formatProgressMessage(bytesRead, totalImageSize);
            ESP_LOGI(TAG, "Pull-OTA progress: %d/%d bytes", bytesRead, totalImageSize);
            telnetServer.telnetPrint(progressMsg);
            if (progressPercent >= 0)
            {
                mqttHandler.sendUpdateProgress(PullOtaHelper::clampProgressPercent(progressPercent));
            }
        }

        // Yield between chunks so higher-priority httpd and telnet tasks stay responsive
        vTaskDelay(pdMS_TO_TICKS(PullOtaHelper::kChunkYieldDelayMs));
    }

    if (ret != ESP_OK)
    {
        logStageError("perform", ret);
        esp_https_ota_abort(otaHandle);
        s_isPullUpdateRunning.store(false);
        vTaskDelete(nullptr);
        return;
    }

    int finalBytesRead = esp_https_ota_get_image_len_read(otaHandle);
    int finalProgressPercent = PullOtaHelper::calculateProgressPercent(finalBytesRead, totalImageSize);
    if (finalProgressPercent >= 0)
    {
        s_otaProgress.store(PullOtaHelper::clampProgressPercent(finalProgressPercent));
    }
    if (PullOtaHelper::shouldLogProgressMilestone(finalBytesRead, totalImageSize, lastReportedStep))
    {
        std::string progressMsg = PullOtaHelper::formatProgressMessage(finalBytesRead, totalImageSize);
        ESP_LOGI(TAG, "Pull-OTA progress: %d/%d bytes", finalBytesRead, totalImageSize);
        telnetServer.telnetPrint(progressMsg);
        if (finalProgressPercent >= 0)
        {
            mqttHandler.sendUpdateProgress(PullOtaHelper::clampProgressPercent(finalProgressPercent));
        }
    }

    if (!esp_https_ota_is_complete_data_received(otaHandle))
    {
        logStageError("verify_complete", ESP_FAIL);
        esp_https_ota_abort(otaHandle);
        s_isPullUpdateRunning.store(false);
        vTaskDelete(nullptr);
        return;
    }

    ret = esp_https_ota_finish(otaHandle);
    if (ret == ESP_OK)
    {
        s_otaProgress.store(100);
        if (totalImageSize <= 0 || lastReportedStep < 100)
        {
            mqttHandler.sendUpdateProgress(100);
        }
        s_otaState.store(WebUiHelper::OtaState::Rebooting);
        ESP_LOGI(TAG, "OTA update successful. Rebooting in 3 seconds...");
        telnetServer.telnetPrint("[OTA] Update successful. Rebooting in 3 seconds...\r\n");
        if (xTaskCreate(&WebServer::restartTask, "restartTask", 4096, nullptr, 5, nullptr) != pdPASS)
        {
            ESP_LOGE(TAG, "Failed to create restartTask, rebooting directly...");
            esp_restart();
        }
    }
    else
    {
        logStageError("finish", ret);
        s_isPullUpdateRunning.store(false);
    }

    vTaskDelete(nullptr);
}

esp_err_t WebServer::sendEmbeddedAsset(httpd_req_t *req,
                                       const uint8_t *start,
                                       const uint8_t *end,
                                       const char *contentType)
{
    size_t length = static_cast<size_t>(end - start);
    // EMBED_TXTFILES appends a trailing NUL byte that should not be sent over HTTP
    if (length > 0 && start[length - 1] == '\0')
    {
        --length;
    }

    httpd_resp_set_type(req, contentType);
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, reinterpret_cast<const char *>(start), static_cast<ssize_t>(length));
}

esp_err_t WebServer::rootGetHandler(httpd_req_t *req)
{
    return sendEmbeddedAsset(req, indexHtmlStart, indexHtmlEnd, "text/html; charset=utf-8");
}

esp_err_t WebServer::styleGetHandler(httpd_req_t *req)
{
    return sendEmbeddedAsset(req, styleCssStart, styleCssEnd, "text/css; charset=utf-8");
}

esp_err_t WebServer::appJsGetHandler(httpd_req_t *req)
{
    return sendEmbeddedAsset(req, appJsStart, appJsEnd, "application/javascript; charset=utf-8");
}

esp_err_t WebServer::configGetHandler(httpd_req_t *req)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    std::string runningSlot = (running != nullptr) ? running->label : "unknown";

    const esp_app_desc_t *appDesc = esp_app_get_description();
    std::string versionStr = std::string(appDesc->version);
    std::string buildInfo = std::string(appDesc->date) + " " + std::string(appDesc->time);

    std::string json = WebUiHelper::buildConfigJson(
        configManager, versionStr, buildInfo, runningSlot, TARGET_BIN_NAME, s_bootId);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store, no-cache, must-revalidate");
    httpd_resp_send(req, json.c_str(), json.length());
    return ESP_OK;
}

esp_err_t WebServer::statusGetHandler(httpd_req_t *req)
{
    WebUiHelper::OtaState currentState = s_otaState.load();
    int currentProgress = s_otaProgress.load();
    std::string errorStr = "";
    if (currentState == WebUiHelper::OtaState::Failed)
    {
        esp_err_t errCode = s_otaErrorCode.load();
        errorStr = (errCode != ESP_OK) ? esp_err_to_name(errCode) : "Update failed";
    }

    std::string json = WebUiHelper::buildStatusJson(s_bootId, currentState, errorStr, currentProgress);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store, no-cache, must-revalidate");
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_send(req, json.c_str(), json.length());
    return ESP_OK;
}

esp_err_t WebServer::savePostHandler(httpd_req_t *req)
{
    int totalLen = req->content_len;
    int received = 0;
    std::string postBody = "";
    char buf[128];

    while (received < totalLen)
    {
        int bytes = httpd_req_recv(req, buf, std::min((int)sizeof(buf) - 1, totalLen - received));
        if (bytes <= 0)
        {
            if (bytes == HTTPD_SOCK_ERR_TIMEOUT)
            {
                continue;
            }
            return ESP_FAIL;
        }
        buf[bytes] = '\0';
        postBody += buf;
        received += bytes;
    }

    std::map<std::string, std::string> params;
    WebUiHelper::parseFormBody(postBody, params);

    WebUiHelper::applyConfigFormParams(params, configManager);

    configManager.saveConfig();

    telnetServer.telnetPrint("[Web] Configuration saved via web interface\r\n");
    ESP_LOGI(TAG, "Configuration updated via web interface. Scheduling reboot...");

    s_otaState.store(WebUiHelper::OtaState::Rebooting);
    std::string response = "{\"status\":\"ok\",\"bootId\":\"" + WebUiHelper::escapeJson(s_bootId) + "\"}";

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_send(req, response.c_str(), response.length());

    xTaskCreate(&WebServer::restartTask, "restartTask", 4096, nullptr, 5, nullptr);

    return ESP_OK;
}

esp_err_t WebServer::updatePostHandler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "Push-OTA firmware upload started (%d bytes)", req->content_len);
    telnetServer.telnetPrint("[OTA] Push firmware upload started...\r\n");
    const esp_partition_t *updatePartition = esp_ota_get_next_update_partition(nullptr);
    if (updatePartition == nullptr)
    {
        ESP_LOGE(TAG, "No OTA partition available");
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    if (req->content_len <= 0 || static_cast<size_t>(req->content_len) > updatePartition->size)
    {
        ESP_LOGE(TAG, "Invalid firmware upload size: %d bytes (partition max: %u bytes)",
                 req->content_len, static_cast<unsigned int>(updatePartition->size));
        telnetServer.telnetPrint("[OTA] Upload rejected: Invalid file size\r\n");
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "File size exceeds partition capacity or is empty");
        return ESP_FAIL;
    }
    constexpr size_t kHeaderCheckSize = sizeof(esp_app_desc_t) + 0x20;
    if (static_cast<size_t>(req->content_len) < kHeaderCheckSize)
    {
        ESP_LOGE(TAG, "Firmware binary too small (%d bytes)", req->content_len);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Binary file is too small to be a valid ESP-IDF image");
        return ESP_FAIL;
    }
    char headerBuf[kHeaderCheckSize];
    size_t headerReceived = 0;
    while (headerReceived < kHeaderCheckSize)
    {
        int bytes = httpd_req_recv(req, headerBuf + headerReceived, kHeaderCheckSize - headerReceived);
        if (bytes <= 0)
        {
            if (bytes == HTTPD_SOCK_ERR_TIMEOUT)
            {
                continue;
            }
            ESP_LOGE(TAG, "Connection lost while reading image header");
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        headerReceived += bytes;
    }
    // Validate ESP image magic (0xE9) and ESP-IDF app descriptor magic (0xABCD5432)
    const uint8_t imageMagic = static_cast<uint8_t>(headerBuf[0]);
    esp_app_desc_t appDesc = {};
    std::memcpy(&appDesc, headerBuf + 0x20, sizeof(appDesc));
    if (imageMagic != 0xE9 || appDesc.magic_word != ESP_APP_DESC_MAGIC_WORD)
    {
        ESP_LOGE(TAG, "Invalid firmware binary header! Magic: 0x%02X (expected 0xE9), AppDesc: 0x%08lX (expected 0x%08lX)",
                 imageMagic, static_cast<unsigned long>(appDesc.magic_word), static_cast<unsigned long>(ESP_APP_DESC_MAGIC_WORD));
        telnetServer.telnetPrint("[OTA] Upload rejected: Not a valid app binary (factory.bin or corrupted)\r\n");
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid firmware header (factory.bin or non-app binary rejected)");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "Valid app binary detected: Project '%.32s', Version '%.32s'", appDesc.project_name, appDesc.version);
    esp_ota_handle_t otaHandle = 0;
    esp_err_t err = esp_ota_begin(updatePartition, OTA_WITH_SEQUENTIAL_WRITES, &otaHandle);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(err));
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    s_otaErrorCode.store(ESP_OK);
    s_otaProgress.store(0);
    s_otaState.store(WebUiHelper::OtaState::Updating);

    err = esp_ota_write(otaHandle, headerBuf, headerReceived);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_write failed for header: %s", esp_err_to_name(err));
        s_otaErrorCode.store(err);
        s_otaState.store(WebUiHelper::OtaState::Failed);
        esp_ota_abort(otaHandle);
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    const int totalBytes = req->content_len;
    int bytesWritten = static_cast<int>(headerReceived);
    s_otaProgress.store(PullOtaHelper::clampProgressPercent(
        PullOtaHelper::calculateProgressPercent(bytesWritten, totalBytes)));

    char buf[1024];
    int remaining = totalBytes - bytesWritten;
    while (remaining > 0)
    {
        int bytes = httpd_req_recv(req, buf, std::min(static_cast<int>(sizeof(buf)), remaining));
        if (bytes <= 0)
        {
            if (bytes == HTTPD_SOCK_ERR_TIMEOUT)
            {
                continue;
            }
            ESP_LOGE(TAG, "Connection lost during OTA upload");
            s_otaErrorCode.store(ESP_FAIL);
            s_otaState.store(WebUiHelper::OtaState::Failed);
            esp_ota_abort(otaHandle);
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        err = esp_ota_write(otaHandle, buf, bytes);
        if (err != ESP_OK)
        {
            ESP_LOGE(TAG, "esp_ota_write failed: %s", esp_err_to_name(err));
            s_otaErrorCode.store(err);
            s_otaState.store(WebUiHelper::OtaState::Failed);
            esp_ota_abort(otaHandle);
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        remaining -= bytes;
        bytesWritten += bytes;
        s_otaProgress.store(PullOtaHelper::clampProgressPercent(
            PullOtaHelper::calculateProgressPercent(bytesWritten, totalBytes)));
    }
    err = esp_ota_end(otaHandle);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_end failed: %s", esp_err_to_name(err));
        s_otaErrorCode.store(err);
        s_otaState.store(WebUiHelper::OtaState::Failed);
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    err = esp_ota_set_boot_partition(updatePartition);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(err));
        s_otaErrorCode.store(err);
        s_otaState.store(WebUiHelper::OtaState::Failed);
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "OTA flash completed successfully. Rebooting...");
    telnetServer.telnetPrint("[OTA] Push upload successful. Rebooting...\r\n");
    s_otaProgress.store(100);
    s_otaState.store(WebUiHelper::OtaState::Rebooting);
    httpd_resp_sendstr(req, "OK");
    xTaskCreate(&WebServer::restartTask, "restartTask", 4096, nullptr, 5, nullptr);
    return ESP_OK;
}

esp_err_t WebServer::pullUpdatePostHandler(httpd_req_t *req)
{
    int totalLen = req->content_len;
    int received = 0;
    std::string postBody = "";
    char buf[128];

    while (received < totalLen)
    {
        int bytes = httpd_req_recv(req, buf, std::min((int)sizeof(buf) - 1, totalLen - received));
        if (bytes <= 0)
        {
            if (bytes == HTTPD_SOCK_ERR_TIMEOUT)
            {
                continue;
            }
            return ESP_FAIL;
        }
        buf[bytes] = '\0';
        postBody += buf;
        received += bytes;
    }

    std::map<std::string, std::string> params;
    WebUiHelper::parseFormBody(postBody, params);

    if (params.find("url") != params.end() && !params["url"].empty())
    {
        bool expected = false;
        if (!s_isPullUpdateRunning.compare_exchange_strong(expected, true))
        {
            ESP_LOGW(TAG, "Pull-OTA already in progress, rejecting concurrent request");
            telnetServer.telnetPrint("[OTA] Pull-OTA already in progress\r\n");
            httpd_resp_set_status(req, "409 Conflict");
            httpd_resp_set_type(req, "text/plain");
            httpd_resp_set_hdr(req, "Connection", "close");
            httpd_resp_sendstr(req, "Pull-OTA update already in progress");
            return ESP_OK;
        }

        pendingPullUrl = params["url"];
        ESP_LOGI(TAG, "Pull-OTA requested for URL: %s", pendingPullUrl.c_str());

        s_otaErrorCode.store(ESP_OK);
        s_otaProgress.store(0);
        s_otaState.store(WebUiHelper::OtaState::Updating);

        std::string response = "{\"status\":\"ok\",\"bootId\":\"" + WebUiHelper::escapeJson(s_bootId) + "\"}";

        httpd_resp_set_type(req, "application/json");
        httpd_resp_set_hdr(req, "Connection", "close");
        httpd_resp_send(req, response.c_str(), response.length());

        if (xTaskCreate(&WebServer::pullUpdateTask,
                        "pullUpdateTask",
                        8192,
                        nullptr,
                        PullOtaHelper::kTaskPriority,
                        nullptr) != pdPASS)
        {
            s_otaErrorCode.store(ESP_ERR_NO_MEM);
            s_otaState.store(WebUiHelper::OtaState::Failed);
            s_isPullUpdateRunning.store(false);
            extern MqttHandler mqttHandler;
            mqttHandler.sendUpdateProgress(-1);
            ESP_LOGE(TAG, "Failed to create pullUpdateTask");
            telnetServer.telnetPrint("[OTA] Failed to start pull update task\r\n");
        }
        return ESP_OK;
    }

    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing URL parameter");
    return ESP_FAIL;
}

void WebServer::setup()
{
    if (s_bootId.empty())
    {
        s_bootId = WebUiHelper::formatBootId(esp_random());
    }
    s_otaState.store(WebUiHelper::OtaState::Idle);
    s_otaErrorCode.store(ESP_OK);
    s_otaProgress.store(0);
    s_isPullUpdateRunning.store(false);

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 16;
    config.stack_size = 8192;
    config.lru_purge_enable = true;

    if (httpd_start(&m_serverHandle, &config) == ESP_OK)
    {
        httpd_uri_t rootUri = {
            .uri = "/",
            .method = HTTP_GET,
            .handler = &WebServer::rootGetHandler,
            .user_ctx = nullptr};
        httpd_register_uri_handler(m_serverHandle, &rootUri);

        httpd_uri_t styleUri = {
            .uri = "/style.css",
            .method = HTTP_GET,
            .handler = &WebServer::styleGetHandler,
            .user_ctx = nullptr};
        httpd_register_uri_handler(m_serverHandle, &styleUri);

        httpd_uri_t appJsUri = {
            .uri = "/app.js",
            .method = HTTP_GET,
            .handler = &WebServer::appJsGetHandler,
            .user_ctx = nullptr};
        httpd_register_uri_handler(m_serverHandle, &appJsUri);

        httpd_uri_t configUri = {
            .uri = "/api/config",
            .method = HTTP_GET,
            .handler = &WebServer::configGetHandler,
            .user_ctx = nullptr};
        httpd_register_uri_handler(m_serverHandle, &configUri);

        httpd_uri_t statusUri = {
            .uri = "/status",
            .method = HTTP_GET,
            .handler = &WebServer::statusGetHandler,
            .user_ctx = nullptr};
        httpd_register_uri_handler(m_serverHandle, &statusUri);

        httpd_uri_t saveUri = {
            .uri = "/save",
            .method = HTTP_POST,
            .handler = &WebServer::savePostHandler,
            .user_ctx = nullptr};
        httpd_register_uri_handler(m_serverHandle, &saveUri);

        httpd_uri_t updateUri = {
            .uri = "/update",
            .method = HTTP_POST,
            .handler = &WebServer::updatePostHandler,
            .user_ctx = nullptr};
        httpd_register_uri_handler(m_serverHandle, &updateUri);

        httpd_uri_t pullUpdateUri = {
            .uri = "/pull_update",
            .method = HTTP_POST,
            .handler = &WebServer::pullUpdatePostHandler,
            .user_ctx = nullptr};
        httpd_register_uri_handler(m_serverHandle, &pullUpdateUri);

        httpd_uri_t saveRepoUri = {
            .uri = "/save_repo",
            .method = HTTP_POST,
            .handler = &WebServer::saveRepoPostHandler,
            .user_ctx = nullptr};
        httpd_register_uri_handler(m_serverHandle, &saveRepoUri);

        ESP_LOGI(TAG, "HTTP web server started on port 80 (with Push & Pull OTA)");
    }
    else
    {
        ESP_LOGE(TAG, "Failed to start HTTP web server");
    }
}

void WebServer::stop()
{
    if (m_serverHandle != nullptr)
    {
        httpd_stop(m_serverHandle);
        m_serverHandle = nullptr;
        ESP_LOGI(TAG, "HTTP web server stopped");
    }
}

void WebServer::triggerUpdateCheck()
{
    bool expected = false;
    if (!s_isUpdateCheckRunning.compare_exchange_strong(expected, true))
    {
        ESP_LOGW(TAG, "Update check already in progress, skipping duplicate request");
        telnetServer.telnetPrint("[OTA] Update check already in progress\r\n");
        return;
    }

    if (xTaskCreate(&WebServer::updateCheckTask, "updateCheckTask", 8192, nullptr, 5, nullptr) != pdPASS)
    {
        s_isUpdateCheckRunning.store(false);
        ESP_LOGE(TAG, "Failed to create updateCheckTask");
        telnetServer.telnetPrint("[OTA] Failed to start update check task\r\n");
    }
}

void WebServer::installLatestUpdate()
{
    if (s_latestDownloadUrl.empty())
    {
        ESP_LOGW(TAG, "No update download URL available to install");
        telnetServer.telnetPrint("[OTA] No update available to install\r\n");
        return;
    }

    bool expected = false;
    if (!s_isPullUpdateRunning.compare_exchange_strong(expected, true))
    {
        ESP_LOGW(TAG, "Pull-OTA already in progress, skipping installLatestUpdate request");
        telnetServer.telnetPrint("[OTA] Pull-OTA already in progress\r\n");
        return;
    }

    pendingPullUrl = s_latestDownloadUrl;
    s_otaErrorCode.store(ESP_OK);
    s_otaProgress.store(0);
    s_otaState.store(WebUiHelper::OtaState::Updating);
    if (xTaskCreate(&WebServer::pullUpdateTask,
                    "pullUpdateTask",
                    8192,
                    nullptr,
                    PullOtaHelper::kTaskPriority,
                    nullptr) != pdPASS)
    {
        s_otaErrorCode.store(ESP_ERR_NO_MEM);
        s_otaState.store(WebUiHelper::OtaState::Failed);
        s_isPullUpdateRunning.store(false);
        extern MqttHandler mqttHandler;
        mqttHandler.sendUpdateProgress(-1);
        ESP_LOGE(TAG, "Failed to create pullUpdateTask");
        telnetServer.telnetPrint("[OTA] Failed to start pull update task\r\n");
    }
}

void WebServer::performUpdateCheck()
{
    ESP_LOGI(TAG, "Checking for updates on repository: %s", configManager.m_githubRepo.c_str());
    telnetServer.telnetPrint("[OTA] Checking GitHub for firmware updates...\r\n");

    std::string apiUrl = UpdateCheckHelper::buildReleasesApiUrl(
        configManager.m_githubRepo,
        configManager.m_githubIncludePrerelease,
        configManager.m_githubIncludeNightly);
    if (apiUrl.empty())
    {
        ESP_LOGW(TAG, "No GitHub repository configured");
        telnetServer.telnetPrint("[OTA] Update check aborted: No GitHub repository configured\r\n");
        return;
    }

    esp_http_client_config_t apiConfig = {};
    apiConfig.url = apiUrl.c_str();
    apiConfig.timeout_ms = 15000;
    apiConfig.crt_bundle_attach = esp_crt_bundle_attach;
    apiConfig.max_redirection_count = 5;

    esp_http_client_handle_t client = esp_http_client_init(&apiConfig);
    if (client == nullptr)
    {
        ESP_LOGW(TAG, "Failed to initialize HTTP client for update check");
        telnetServer.telnetPrint("[OTA] Update check failed: HTTP client initialization error\r\n");
        return;
    }

    esp_http_client_set_header(client, "User-Agent", "ESP32-HeatMeterGateway");
    esp_http_client_set_header(client, "Accept", "application/vnd.github.v3+json");

    std::string responseBody;
    bool isRequestOk = false;
    bool isResponseTruncated = false;

    esp_err_t openErr = esp_http_client_open(client, 0);
    if (openErr != ESP_OK)
    {
        ESP_LOGW(TAG, "GitHub update check HTTP open failed: %s", esp_err_to_name(openErr));
        telnetServer.telnetPrint(std::string("[OTA] Update check HTTP request failed: ") + esp_err_to_name(openErr) + "\r\n");
    }
    else
    {
        int64_t contentLength = esp_http_client_fetch_headers(client);
        int statusCode = esp_http_client_get_status_code(client);

        if (contentLength < 0)
        {
            ESP_LOGW(TAG, "GitHub update check failed to fetch HTTP headers");
            telnetServer.telnetPrint("[OTA] Update check failed: Unable to read HTTP headers\r\n");
        }
        else if (statusCode != 200)
        {
            ESP_LOGW(TAG, "GitHub update check returned HTTP status %d", statusCode);
            telnetServer.telnetPrint("[OTA] Update check failed: GitHub API returned HTTP " + std::to_string(statusCode) + "\r\n");
        }
        else
        {
            char buf[512];
            int readBytes = 0;
            while ((readBytes = esp_http_client_read(client, buf, sizeof(buf))) > 0)
            {
                if (responseBody.length() + static_cast<size_t>(readBytes) > UpdateCheckHelper::kMaxResponseBytes)
                {
                    isResponseTruncated = true;
                    break;
                }
                responseBody.append(buf, static_cast<size_t>(readBytes));
            }

            if (readBytes < 0)
            {
                ESP_LOGW(TAG, "GitHub update check HTTP read failed (err=%d)", readBytes);
                telnetServer.telnetPrint("[OTA] Update check failed: Error reading HTTP response\r\n");
            }
            else if (isResponseTruncated)
            {
                ESP_LOGW(TAG, "GitHub update check response exceeded %u byte limit and was truncated",
                         static_cast<unsigned int>(UpdateCheckHelper::kMaxResponseBytes));
                telnetServer.telnetPrint("[OTA] Update check failed: GitHub API response exceeded size limit\r\n");
            }
            else
            {
                isRequestOk = true;
            }
        }
        esp_http_client_close(client);
    }
    esp_http_client_cleanup(client);

    if (!isRequestOk)
    {
        return;
    }

    UpdateCheckHelper::ReleaseInfo foundRelease;
    if (!UpdateCheckHelper::parseReleasesJson(
            responseBody,
            TARGET_BIN_NAME,
            configManager.m_githubIncludePrerelease,
            configManager.m_githubIncludeNightly,
            foundRelease))
    {
        ESP_LOGW(TAG, "Failed to parse GitHub releases JSON (%u bytes)",
                 static_cast<unsigned int>(responseBody.length()));
        telnetServer.telnetPrint("[OTA] Update check failed: Failed to parse GitHub JSON response\r\n");
        return;
    }

    // Use local variables for parsed values and update static cache only after parsing completes
    std::string foundVersion = foundRelease.m_version;
    std::string downloadUrl = foundRelease.m_downloadUrl;
    std::string releaseUrl = foundRelease.m_releaseUrl;
    std::string releaseTitle = foundRelease.m_releaseTitle;

    s_latestFoundVersion = foundVersion;
    s_latestDownloadUrl = downloadUrl;
    s_latestReleaseUrl = releaseUrl;
    s_latestReleaseTitle = releaseTitle;

    // Report update state to Home Assistant
    const esp_app_desc_t *appDesc = esp_app_get_description();
    std::string reportVersion = s_latestFoundVersion.empty() ? appDesc->version : s_latestFoundVersion;

    extern MqttHandler mqttHandler;
    mqttHandler.sendUpdateState(reportVersion, s_latestReleaseUrl, s_latestReleaseTitle);

    ESP_LOGI(TAG, "Update check finished. Latest version: %s (Installed: %s)", reportVersion.c_str(), appDesc->version);
    telnetServer.telnetPrint("[OTA] Update check finished\r\n");
}

void WebServer::updateCheckTask(void *pvParameters)
{
    (void)pvParameters;
    performUpdateCheck();
    s_isUpdateCheckRunning.store(false);
    vTaskDelete(nullptr);
}

esp_err_t WebServer::saveRepoPostHandler(httpd_req_t *req)
{
    int totalLen = req->content_len;
    int received = 0;
    std::string postBody = "";
    char buf[128];

    while (received < totalLen)
    {
        int bytes = httpd_req_recv(req, buf, std::min((int)sizeof(buf) - 1, totalLen - received));
        if (bytes <= 0)
        {
            if (bytes == HTTPD_SOCK_ERR_TIMEOUT) continue;
            return ESP_FAIL;
        }
        buf[bytes] = '\0';
        postBody += buf;
        received += bytes;
    }

    std::map<std::string, std::string> params;
    WebUiHelper::parseFormBody(postBody, params);

    if (params.find("gh_repo") != params.end()) configManager.m_githubRepo = params["gh_repo"];
    configManager.m_githubAutoCheck = (params.find("gh_auto_check") != params.end() && params["gh_auto_check"] == "1");
    configManager.m_githubAutoUpdate = (params.find("gh_auto_update") != params.end() && params["gh_auto_update"] == "1");
    configManager.m_githubIncludePrerelease = (params.find("gh_pre") != params.end() && params["gh_pre"] == "1");
    configManager.m_githubIncludeNightly = (params.find("gh_nightly") != params.end() && params["gh_nightly"] == "1");

    configManager.saveConfig();
    ESP_LOGI(TAG, "Saved GitHub Repo settings: %s (AutoCheck: %d, AutoUpdate: %d, Pre: %d, Nightly: %d)",
             configManager.m_githubRepo.c_str(),
             configManager.m_githubAutoCheck,
             configManager.m_githubAutoUpdate,
             configManager.m_githubIncludePrerelease,
             configManager.m_githubIncludeNightly);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");

    if (configManager.m_githubAutoCheck)
    {
        triggerUpdateCheck();
    }
    return ESP_OK;
}

bool WebServer::confirmRunningFirmware()
{
    return FirmwareValidator::confirmRunningFirmware();
}