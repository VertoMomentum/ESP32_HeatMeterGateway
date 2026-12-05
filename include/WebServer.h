#pragma once

#include <atomic>
#include <string>
#include "esp_err.h"
#include "esp_http_server.h"
#include "esp_http_client.h"
#include "WebUiHelper.h"

class WebServer
{
private:
    httpd_handle_t m_serverHandle = nullptr;

    static std::string pendingPullUrl;
    static std::string s_latestFoundVersion;
    static std::string s_latestDownloadUrl;
    static std::string s_latestReleaseUrl;
    static std::string s_latestReleaseTitle;
    static std::string s_bootId;
    static std::atomic<bool> s_isUpdateCheckRunning;
    static std::atomic<bool> s_isPullUpdateRunning;
    static std::atomic<WebUiHelper::OtaState> s_otaState;
    static std::atomic<esp_err_t> s_otaErrorCode;
    static std::atomic<int> s_otaProgress;
    static esp_err_t httpClientInitCb(esp_http_client_handle_t httpClient);
    static esp_err_t sendEmbeddedAsset(httpd_req_t *req,
                                       const uint8_t *start,
                                       const uint8_t *end,
                                       const char *contentType);
    static esp_err_t rootGetHandler(httpd_req_t *req);
    static esp_err_t styleGetHandler(httpd_req_t *req);
    static esp_err_t appJsGetHandler(httpd_req_t *req);
    static esp_err_t configGetHandler(httpd_req_t *req);
    static esp_err_t statusGetHandler(httpd_req_t *req);
    static esp_err_t savePostHandler(httpd_req_t *req);
    static esp_err_t updatePostHandler(httpd_req_t *req);
    static esp_err_t pullUpdatePostHandler(httpd_req_t *req);
    static esp_err_t saveRepoPostHandler(httpd_req_t *req);
    static void restartTask(void *pvParameters);
    static void pullUpdateTask(void *pvParameters);
    static void updateCheckTask(void *pvParameters);
    static void performUpdateCheck();

public:
    void setup();
    void stop();
    static void triggerUpdateCheck();
    static void installLatestUpdate();
    static bool confirmRunningFirmware();
};
