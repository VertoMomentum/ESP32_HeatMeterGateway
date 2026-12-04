#include "sdkconfig.h"
#include "WebServer.h"
#include "WebUiHelper.h"
#include "ConfigManager.h"
#include "TelnetServer.h"
#include "MqttHandler.h"
#include "WifiManager.h"
#include "esp_log.h"
#include "esp_system.h"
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

std::string WebServer::pendingPullUrl = "";
std::string WebServer::s_latestFoundVersion = "";
std::string WebServer::s_latestDownloadUrl = "";
std::string WebServer::s_latestReleaseUrl = "";
std::string WebServer::s_latestReleaseTitle = "";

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

esp_err_t WebServer::httpClientInitCb(esp_http_client_handle_t http_client)
{
    esp_http_client_set_header(http_client, "User-Agent", "ESP32-HeatMeterGateway");
    return ESP_OK;
}

#if defined(CONFIG_IDF_TARGET_ESP32S3)
static const char *TARGET_BIN_NAME = "firmware-esp32-s3.bin";
#else
static const char *TARGET_BIN_NAME = "firmware-esp32-c3.bin";
#endif

void WebServer::pullUpdateTask(void *pvParameters)
{
    ESP_LOGI(TAG, "Starting Pull-OTA process for: %s", pendingPullUrl.c_str());
    telnetServer.telnetPrint("[OTA] Starting remote download from URL...\r\n");

    esp_http_client_config_t httpConfig = {};
    httpConfig.url = pendingPullUrl.c_str();
    httpConfig.timeout_ms = 30000;
    httpConfig.buffer_size = 4096;
    httpConfig.buffer_size_tx = 1024;
    httpConfig.crt_bundle_attach = esp_crt_bundle_attach;
    httpConfig.max_redirection_count = 5;
    httpConfig.keep_alive_enable = true;

    esp_https_ota_config_t otaConfig = {};
    otaConfig.http_config = &httpConfig;
    otaConfig.http_client_init_cb = &WebServer::httpClientInitCb;

    esp_err_t ret = esp_https_ota(&otaConfig);
    if (ret == ESP_OK)
    {
        ESP_LOGI(TAG, "OTA update successful. Rebooting in 3 seconds...");
        telnetServer.telnetPrint("[OTA] Update successful. Rebooting in 3 seconds...\r\n");
        xTaskCreate(&WebServer::restartTask, "restartTask", 4096, nullptr, 5, nullptr);
    }
    else
    {
        ESP_LOGE(TAG, "HTTPS OTA failed: %s", esp_err_to_name(ret));
        telnetServer.telnetPrint("[OTA] HTTPS OTA failed\r\n");
    }

    vTaskDelete(nullptr);
}

esp_err_t WebServer::rootGetHandler(httpd_req_t *req)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    std::string runningSlot = (running != nullptr) ? running->label : "unknown";

    const esp_app_desc_t *appDesc = esp_app_get_description();
    std::string versionStr = std::string(appDesc->version);
    std::string buildInfo = std::string(appDesc->date) + " " + std::string(appDesc->time);

    std::string html = WebUiHelper::buildRootHtml(configManager, versionStr, buildInfo, runningSlot, TARGET_BIN_NAME);

    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, html.c_str(), html.length());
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

    std::string response = "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Saved</title></head><body>"
                           "<h2>Configuration Saved!</h2><p>Restarting ESP in 3 seconds...</p></body></html>";

    httpd_resp_set_type(req, "text/html");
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
    const esp_app_desc_t *appDesc = reinterpret_cast<const esp_app_desc_t *>(headerBuf + 0x20);
    if (imageMagic != 0xE9 || appDesc->magic_word != ESP_APP_DESC_MAGIC_WORD)
    {
        ESP_LOGE(TAG, "Invalid firmware binary header! Magic: 0x%02X (expected 0xE9), AppDesc: 0x%08lX (expected 0x%08lX)",
                 imageMagic, static_cast<unsigned long>(appDesc->magic_word), static_cast<unsigned long>(ESP_APP_DESC_MAGIC_WORD));
        telnetServer.telnetPrint("[OTA] Upload rejected: Not a valid app binary (factory.bin or corrupted)\r\n");
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid firmware header (factory.bin or non-app binary rejected)");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "Valid app binary detected: Project '%s', Version '%s'", appDesc->project_name, appDesc->version);
    esp_ota_handle_t otaHandle = 0;
    esp_err_t err = esp_ota_begin(updatePartition, OTA_WITH_SEQUENTIAL_WRITES, &otaHandle);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(err));
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    err = esp_ota_write(otaHandle, headerBuf, headerReceived);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_write failed for header: %s", esp_err_to_name(err));
        esp_ota_abort(otaHandle);
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    char buf[1024];
    int remaining = req->content_len - headerReceived;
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
            esp_ota_abort(otaHandle);
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        err = esp_ota_write(otaHandle, buf, bytes);
        if (err != ESP_OK)
        {
            ESP_LOGE(TAG, "esp_ota_write failed: %s", esp_err_to_name(err));
            esp_ota_abort(otaHandle);
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        remaining -= bytes;
    }
    err = esp_ota_end(otaHandle);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_end failed: %s", esp_err_to_name(err));
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    err = esp_ota_set_boot_partition(updatePartition);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(err));
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "OTA flash completed successfully. Rebooting...");
    telnetServer.telnetPrint("[OTA] Push upload successful. Rebooting...\r\n");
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
        pendingPullUrl = params["url"];
        ESP_LOGI(TAG, "Pull-OTA requested for URL: %s", pendingPullUrl.c_str());

        std::string response = "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Updating</title></head><body>"
                               "<h2>Pull Update Started!</h2><p>Downloading and flashing firmware in the background...</p>"
                               "<p>Check Telnet log for real-time progress. ESP will reboot on success.</p></body></html>";

        httpd_resp_set_type(req, "text/html");
        httpd_resp_send(req, response.c_str(), response.length());

        xTaskCreate(&WebServer::pullUpdateTask, "pullUpdateTask", 8192, nullptr, 5, nullptr);
        return ESP_OK;
    }

    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing URL parameter");
    return ESP_FAIL;
}

void WebServer::setup()
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 8;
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
    xTaskCreate(&WebServer::updateCheckTask, "updateCheckTask", 8192, nullptr, 5, nullptr);
}

void WebServer::installLatestUpdate()
{
    if (s_latestDownloadUrl.empty())
    {
        ESP_LOGW(TAG, "No update download URL available to install");
        telnetServer.telnetPrint("[OTA] No update available to install\r\n");
        return;
    }
    pendingPullUrl = s_latestDownloadUrl;
    xTaskCreate(&WebServer::pullUpdateTask, "pullUpdateTask", 8192, nullptr, 5, nullptr);
}

void WebServer::updateCheckTask(void *pvParameters)
{
    ESP_LOGI(TAG, "Checking for updates on repository: %s", configManager.m_githubRepo.c_str());
    telnetServer.telnetPrint("[OTA] Checking GitHub for firmware updates...\r\n");

    if (configManager.m_githubRepo.empty())
    {
        ESP_LOGW(TAG, "No GitHub repository configured");
        vTaskDelete(nullptr);
        return;
    }

    std::string apiUrl = "https://api.github.com/repos/" + configManager.m_githubRepo + "/releases?per_page=3";

    esp_http_client_config_t apiConfig = {};
    apiConfig.url = apiUrl.c_str();
    apiConfig.timeout_ms = 15000;
    apiConfig.crt_bundle_attach = esp_crt_bundle_attach;
    apiConfig.max_redirection_count = 5;

    esp_http_client_handle_t client = esp_http_client_init(&apiConfig);
    if (client == nullptr)
    {
        vTaskDelete(nullptr);
        return;
    }

    esp_http_client_set_header(client, "User-Agent", "ESP32-HeatMeterGateway");
    esp_http_client_set_header(client, "Accept", "application/vnd.github.v3+json");

    if (esp_http_client_open(client, 0) == ESP_OK)
    {
        esp_http_client_fetch_headers(client);
        std::string responseBody;
        char buf[512];
        int readBytes = 0;
        while ((readBytes = esp_http_client_read(client, buf, sizeof(buf) - 1)) > 0)
        {
            buf[readBytes] = '\0';
            responseBody += buf;
            if (responseBody.length() > 32768) break; // Schutz vor übergroßem JSON
        }
        esp_http_client_close(client);

        cJSON *releases = cJSON_Parse(responseBody.c_str());
        if (releases != nullptr && cJSON_IsArray(releases))
        {
            int releaseCount = cJSON_GetArraySize(releases);
            for (int i = 0; i < releaseCount; i++)
            {
                cJSON *rel = cJSON_GetArrayItem(releases, i);
                cJSON *draftItem = cJSON_GetObjectItem(rel, "draft");
                if (draftItem && cJSON_IsTrue(draftItem)) continue;

                cJSON *tagItem = cJSON_GetObjectItem(rel, "tag_name");
                cJSON *nameItem = cJSON_GetObjectItem(rel, "name");
                cJSON *preItem = cJSON_GetObjectItem(rel, "prerelease");
                cJSON *htmlUrlItem = cJSON_GetObjectItem(rel, "html_url");

                std::string tagName = tagItem ? tagItem->valuestring : "";
                std::string releaseName = nameItem ? nameItem->valuestring : tagName;
                bool isPrerelease = preItem && cJSON_IsTrue(preItem);

                bool isNightly = (tagName.find("nightly") != std::string::npos || releaseName.find("nightly") != std::string::npos);
                if (isNightly && !configManager.m_githubIncludeNightly) continue;
                if (isPrerelease && !isNightly && !configManager.m_githubIncludePrerelease) continue;

                // Passendes Binary in Assets suchen
                cJSON *assets = cJSON_GetObjectItem(rel, "assets");
                if (assets && cJSON_IsArray(assets))
                {
                    int assetCount = cJSON_GetArraySize(assets);
                    for (int j = 0; j < assetCount; j++)
                    {
                        cJSON *asset = cJSON_GetArrayItem(assets, j);
                        cJSON *aName = cJSON_GetObjectItem(asset, "name");
                        cJSON *aUrl = cJSON_GetObjectItem(asset, "browser_download_url");

                        if (aName && aUrl && std::string(aName->valuestring) == TARGET_BIN_NAME)
                        {
                            s_latestFoundVersion = tagName;
                            s_latestDownloadUrl = aUrl->valuestring;
                            s_latestReleaseUrl = htmlUrlItem ? htmlUrlItem->valuestring : "";
                            s_latestReleaseTitle = releaseName;
                            break;
                        }
                    }
                }
                if (!s_latestFoundVersion.empty()) break;
            }
            cJSON_Delete(releases);
        }
    }
    esp_http_client_cleanup(client);

    // Status an Home Assistant melden
    const esp_app_desc_t *appDesc = esp_app_get_description();
    std::string reportVersion = s_latestFoundVersion.empty() ? appDesc->version : s_latestFoundVersion;
    
    extern MqttHandler mqttHandler;
    mqttHandler.sendUpdateState(reportVersion, s_latestReleaseUrl, s_latestReleaseTitle);

    ESP_LOGI(TAG, "Update check finished. Latest version: %s (Installed: %s)", reportVersion.c_str(), appDesc->version);
    telnetServer.telnetPrint("[OTA] Update check finished\r\n");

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

void WebServer::confirmRunningFirmware()
{
    const esp_partition_t *runningPartition = esp_ota_get_running_partition();
    esp_ota_img_states_t otaState;
    if (esp_ota_get_state_partition(runningPartition, &otaState) == ESP_OK)
    {
        if (otaState == ESP_OTA_IMG_PENDING_VERIFY)
        {
            esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
            if (err == ESP_OK)
            {
                ESP_LOGI(TAG, "Running firmware confirmed valid. Rollback cancelled.");
            }
            else
            {
                ESP_LOGW(TAG, "Failed to confirm firmware: %s", esp_err_to_name(err));
            }
        }
    }
}