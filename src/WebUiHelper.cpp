#include "WebUiHelper.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <sstream>

std::string WebUiHelper::escapeHtml(const std::string &input)
{
    std::string escaped;
    escaped.reserve(input.length());

    for (char c : input)
    {
        switch (c)
        {
            case '&':
                escaped += "&amp;";
                break;
            case '<':
                escaped += "&lt;";
                break;
            case '>':
                escaped += "&gt;";
                break;
            case '"':
                escaped += "&quot;";
                break;
            case '\'':
                escaped += "&#39;";
                break;
            default:
                escaped += c;
                break;
        }
    }

    return escaped;
}

std::string WebUiHelper::escapeJson(const std::string &input)
{
    std::string escaped;
    escaped.reserve(input.length());

    for (unsigned char c : input)
    {
        switch (c)
        {
            case '"':
                escaped += "\\\"";
                break;
            case '\\':
                escaped += "\\\\";
                break;
            case '\b':
                escaped += "\\b";
                break;
            case '\f':
                escaped += "\\f";
                break;
            case '\n':
                escaped += "\\n";
                break;
            case '\r':
                escaped += "\\r";
                break;
            case '\t':
                escaped += "\\t";
                break;
            case '<':
                escaped += "\\u003c";
                break;
            case '>':
                escaped += "\\u003e";
                break;
            default:
                if (c < 0x20)
                {
                    char hexBuf[7];
                    std::snprintf(hexBuf, sizeof(hexBuf), "\\u%04x", static_cast<unsigned int>(c));
                    escaped += hexBuf;
                }
                else
                {
                    escaped += static_cast<char>(c);
                }
                break;
        }
    }

    return escaped;
}

std::string WebUiHelper::urlDecode(const std::string &src)
{
    std::string result;
    result.reserve(src.length());

    for (size_t i = 0; i < src.length(); ++i)
    {
        if (src[i] == '+')
        {
            result += ' ';
        }
        else if (src[i] == '%' && i + 2 < src.length() &&
                 std::isxdigit(static_cast<unsigned char>(src[i + 1])) &&
                 std::isxdigit(static_cast<unsigned char>(src[i + 2])))
        {
            int hexVal = 0;
            std::sscanf(src.substr(i + 1, 2).c_str(), "%x", &hexVal);
            result += static_cast<char>(hexVal);
            i += 2;
        }
        else
        {
            result += src[i];
        }
    }

    return result;
}

void WebUiHelper::parseFormBody(const std::string &body, std::map<std::string, std::string> &params)
{
    std::istringstream stream(body);
    std::string pair;

    while (std::getline(stream, pair, '&'))
    {
        size_t equalPos = pair.find('=');
        if (equalPos != std::string::npos)
        {
            std::string key = urlDecode(pair.substr(0, equalPos));
            std::string value = urlDecode(pair.substr(equalPos + 1));
            params[key] = value;
        }
    }
}

std::string WebUiHelper::getPasswordPlaceholder(const std::string &password)
{
    return password.empty() ? "Not set" : "Saved (leave empty to keep)";
}

std::string WebUiHelper::formatBootId(uint32_t randomValue)
{
    char bootIdBuf[9];
    std::snprintf(bootIdBuf, sizeof(bootIdBuf), "%08lx", static_cast<unsigned long>(randomValue));
    return std::string(bootIdBuf);
}

std::string WebUiHelper::otaStateToString(OtaState state)
{
    switch (state)
    {
        case OtaState::Idle:
            return "idle";
        case OtaState::Updating:
            return "updating";
        case OtaState::Rebooting:
            return "rebooting";
        case OtaState::Failed:
            return "failed";
        default:
            return "unknown";
    }
}

std::string WebUiHelper::buildStatusJson(const std::string &bootId,
                                         OtaState otaState,
                                         const std::string &otaError,
                                         int otaProgress)
{
    int clampedProgress = std::max(0, std::min(100, otaProgress));
    std::string json = "{\"bootId\":\"" + escapeJson(bootId) +
                       "\",\"otaState\":\"" + otaStateToString(otaState) +
                       "\",\"otaProgress\":" + std::to_string(clampedProgress);
    if (!otaError.empty())
    {
        json += ",\"otaError\":\"" + escapeJson(otaError) + "\"";
    }
    json += "}";
    return json;
}

std::string WebUiHelper::buildRebootPollScript()
{
    return R"(function startRebootPolling(initialBootId, isPullUpdate) {
  var statusEl = document.getElementById('rebootStatus');
  var hintEl = document.getElementById('rebootHint');
  var spinnerEl = document.getElementById('rebootSpinner');
  var progressBarEl = document.getElementById('otaProgressBar');
  var progressTextEl = document.getElementById('otaProgressText');
  var hasDisconnected = false;
  var attempts = 0;
  var hintThreshold = isPullUpdate ? 60 : 15;
  var pollIntervalMs = 2000;
  var requestTimeoutMs = 2500;

  function setStatus(text, isError) {
    if (statusEl) {
      statusEl.textContent = text;
      if (isError) {
        statusEl.style.color = '#c0392b';
        statusEl.style.fontWeight = 'bold';
      }
    }
  }

  function setProgress(percent, isError) {
    var clamped = Math.max(0, Math.min(100, Math.round(percent)));
    if (progressBarEl) {
      progressBarEl.style.width = clamped + '%';
      if (isError) {
        progressBarEl.style.background = '#c0392b';
      }
    }
    if (progressTextEl) {
      progressTextEl.textContent = clamped + '%';
      if (isError) {
        progressTextEl.style.color = '#c0392b';
      }
    }
  }

  function redirectHome() {
    setStatus('Device is back online! Redirecting to main page...', false);
    window.location.replace('/');
  }

  function scheduleNext() {
    attempts++;
    if (hintEl && attempts >= hintThreshold) {
      hintEl.style.display = 'block';
    }
    setTimeout(pollStatus, pollIntervalMs);
  }

  function pollStatus() {
    var xhr = new XMLHttpRequest();
    xhr.open('GET', '/status?_=' + Date.now(), true);
    xhr.timeout = requestTimeoutMs;

    xhr.onload = function() {
      if (xhr.status === 200) {
        try {
          var data = JSON.parse(xhr.responseText);
          if (initialBootId && data.bootId && data.bootId !== initialBootId) {
            redirectHome();
            return;
          }
          if (!initialBootId && hasDisconnected) {
            redirectHome();
            return;
          }
          if (data.otaState === 'failed') {
            if (spinnerEl) {
              spinnerEl.style.display = 'none';
            }
            if (typeof data.otaProgress === 'number') {
              setProgress(data.otaProgress, true);
            } else if (progressBarEl) {
              progressBarEl.style.background = '#c0392b';
            }
            var errMsg = 'Firmware update failed' + (data.otaError ? ': ' + data.otaError : '.');
            setStatus(errMsg, true);
            return;
          }
          if (data.otaState === 'updating') {
            var pct = (typeof data.otaProgress === 'number') ? Math.max(0, Math.min(100, Math.round(data.otaProgress))) : 0;
            setProgress(pct, false);
            setStatus('Downloading and flashing firmware... ' + pct + '%', false);
          } else if (data.otaState === 'rebooting') {
            setProgress(100, false);
            setStatus(isPullUpdate ? 'Firmware flashed (100%). Restarting ESP...' : 'Restarting ESP...', false);
          }
        } catch (e) {
          if (hasDisconnected) {
            redirectHome();
            return;
          }
        }
        scheduleNext();
      } else if (xhr.status === 404) {
        redirectHome();
      } else {
        scheduleNext();
      }
    };

    xhr.onerror = function() {
      hasDisconnected = true;
      setStatus('ESP is restarting... Waiting for device to come back online...', false);
      scheduleNext();
    };

    xhr.ontimeout = function() {
      hasDisconnected = true;
      setStatus('ESP is restarting... Waiting for device to come back online...', false);
      scheduleNext();
    };

    xhr.send();
  }

  setTimeout(pollStatus, pollIntervalMs);
})";
}

std::string WebUiHelper::buildRebootHtml(const std::string &title,
                                         const std::string &heading,
                                         const std::string &message,
                                         const std::string &bootId,
                                         bool isPullUpdate)
{
    std::string progressSection = isPullUpdate
        ? "<div id='otaProgressWrap' class='progress-wrap'>"
          "<div class='progress-track'><div id='otaProgressBar' class='progress-fill'></div></div>"
          "<div id='otaProgressText' class='progress-label'>0%</div>"
          "</div>"
        : "";

    std::string extraInfo = isPullUpdate
        ? "<p class='info'>Check Telnet log for real-time progress. This page will automatically return to the main page once the update and reboot are complete.</p>"
        : "<p class='info'>This page will automatically return to the main page once the device is back online.</p>";

    std::string hintText = isPullUpdate
        ? "Still waiting for update and reboot. Check Telnet logs or return to the main page manually."
        : "Taking longer than expected. If you changed Wi-Fi settings, reconnect to your network and open the device at its new IP address.";

    std::string html = R"(<!DOCTYPE html><html><head><meta charset='utf-8'>
<meta name='viewport' content='width=device-width, initial-scale=1'>
<title>)" + escapeHtml(title) + R"(</title>
<style>
  body { font-family: Arial, sans-serif; background: #f4f6f8; margin: 0; padding: 20px; color: #333; }
  .card { max-width: 500px; margin: 0 auto 20px auto; background: #fff; padding: 25px; border-radius: 8px; box-shadow: 0 4px 12px rgba(0,0,0,0.1); }
  h2 { margin-top: 0; color: #222; }
  .info { font-size: 13px; color: #666; margin-top: 10px; }
  .status-row { display: flex; align-items: center; gap: 12px; margin: 15px 0; }
  .spinner { width: 22px; height: 22px; border: 3px solid #e0e0e0; border-top: 3px solid #0066cc; border-radius: 50%; animation: spin 1s linear infinite; flex-shrink: 0; }
  @keyframes spin { 0% { transform: rotate(0deg); } 100% { transform: rotate(360deg); } }
  .progress-wrap { margin: 14px 0; }
  .progress-track { width: 100%; height: 18px; background: #e9ecef; border-radius: 9px; overflow: hidden; }
  .progress-fill { height: 100%; width: 0%; background: #0066cc; border-radius: 9px; transition: width 0.3s ease; }
  .progress-label { font-size: 13px; font-weight: bold; color: #444; margin-top: 6px; text-align: right; }
  a.btn { display: inline-block; margin-top: 15px; padding: 10px 16px; background: #0066cc; color: #fff; text-decoration: none; border-radius: 4px; font-size: 14px; }
  a.btn:hover { background: #0052a3; }
</style>
</head><body>
<div class='card'>
  <h2>)" + escapeHtml(heading) + R"(</h2>
  <div class='status-row'>
    <div id='rebootSpinner' class='spinner'></div>
    <p id='rebootStatus' style='margin:0;'>)" + escapeHtml(message) + R"(</p>
  </div>
  )" + progressSection + R"(
  )" + extraInfo + R"(
  <p id='rebootHint' class='info' style='display:none;'>)" + escapeHtml(hintText) + R"(</p>
  <a class='btn' href='/'>Back to Main Page</a>
</div>
<script>
)" + buildRebootPollScript() + R"(
startRebootPolling(")" + escapeJson(bootId) + R"(", )" + (isPullUpdate ? "true" : "false") + R"();
</script>
</body></html>)";

    return html;
}

std::string WebUiHelper::buildRootHtml(const ConfigManager &config,
                                       const std::string &versionStr,
                                       const std::string &buildInfo,
                                       const std::string &runningSlot,
                                       const std::string &targetBinName,
                                       const std::string &bootId)
{
    std::string wifiPassPlaceholder = getPasswordPlaceholder(config.m_wifiPassword);
    std::string mqttPassPlaceholder = getPasswordPlaceholder(config.m_mqttPassword);

    std::string html = R"(<!DOCTYPE html><html><head><meta charset='utf-8'>
<meta name='viewport' content='width=device-width, initial-scale=1'>
<title>Heat Meter Configuration</title>
<style>
  body { font-family: Arial, sans-serif; background: #f4f6f8; margin: 0; padding: 20px; color: #333; }
  .card { max-width: 500px; margin: 0 auto 20px auto; background: #fff; padding: 25px; border-radius: 8px; box-shadow: 0 4px 12px rgba(0,0,0,0.1); }
  h2 { margin-top: 0; color: #222; }
  h3 { margin-top: 25px; border-bottom: 2px solid #eee; padding-bottom: 8px; color: #444; }
  label { font-weight: bold; display: block; margin-top: 15px; margin-bottom: 5px; color: #555; font-size: 14px; }
  input[type=text], input[type=password], input[type=number], input[type=file] { width: 100%; padding: 10px; box-sizing: border-box; border: 1px solid #ccc; border-radius: 4px; }
  .checkbox-label { margin-top: 15px; display: flex; align-items: center; gap: 10px; cursor: pointer; }
  button { margin-top: 20px; width: 100%; padding: 12px; background: #0066cc; color: white; border: none; border-radius: 4px; font-size: 16px; cursor: pointer; }
  button:hover { background: #0052a3; }
  button.secondary { background: #28a745; }
  button.secondary:hover { background: #218838; }
  .info { font-size: 13px; color: #666; margin-top: 5px; }
  .status-row { display: flex; align-items: center; gap: 12px; margin: 15px 0; }
  .spinner { width: 22px; height: 22px; border: 3px solid #e0e0e0; border-top: 3px solid #0066cc; border-radius: 50%; animation: spin 1s linear infinite; flex-shrink: 0; }
  @keyframes spin { 0% { transform: rotate(0deg); } 100% { transform: rotate(360deg); } }
  .progress-wrap { margin: 14px 0; }
  .progress-track { width: 100%; height: 18px; background: #e9ecef; border-radius: 9px; overflow: hidden; }
  .progress-fill { height: 100%; width: 0%; background: #0066cc; border-radius: 9px; transition: width 0.2s ease; }
  .progress-label { font-size: 13px; font-weight: bold; color: #444; margin-top: 6px; text-align: right; }
</style>
</head><body>
<div class='card'>
  <h2>Landis+Gyr T550 Gateway</h2>
  <div class='info'>Version: <b>)" + escapeHtml(versionStr) + R"(</b> | Built: <b>)" + escapeHtml(buildInfo) + R"(</b> | Active Partition: <b>)" + escapeHtml(runningSlot) + R"(</b></div>

  <h3>System Configuration</h3>
  <form action='/save' method='POST'>
    <label>WiFi SSID</label>
    <input type='text' name='wifi_ssid' value=')" + escapeHtml(config.m_wifiSsid) + R"('>
    <label>WiFi Password</label>
    <input type='password' name='wifi_pass' placeholder=')" + wifiPassPlaceholder + R"('>
    <label>MQTT Broker (IP / Host)</label>
    <input type='text' name='mqtt_server' value=')" + escapeHtml(config.m_mqttServer) + R"('>
    <label>MQTT Port</label>
    <input type='number' name='mqtt_port' value=')" + std::to_string(config.m_mqttPort) + R"('>
    <label>MQTT User</label>
    <input type='text' name='mqtt_user' value=')" + escapeHtml(config.m_mqttUser) + R"('>
    <label>MQTT Password</label>
    <input type='password' name='mqtt_pass' placeholder=')" + mqttPassPlaceholder + R"('>
    <label>MQTT State Topic</label>
    <input type='text' name='mqtt_topic' value=')" + escapeHtml(config.m_mqttTopic) + R"('>
    <label>Read Interval (seconds)</label>
    <input type='number' name='read_interval_s' value=')" + std::to_string(config.m_readIntervalSeconds) + R"('>
    <label class='checkbox-label'>
      <input type='checkbox' name='dummy_mode' value='1' )" + (config.m_dummyMode ? "checked" : "") + R"(>
      Dummy Mode (Emulate data via Telnet)
    </label>
    <button type='submit'>Save Configuration & Restart</button>
  </form>

  <h3>Firmware Update (Push)</h3>
  <form action='/update' method='POST' enctype='application/octet-stream'>
    <label>Upload firmware.bin</label>
    <input type='file' id='fileInput' onchange='uploadFile()'>
    <div class='info'>Uploads and flashes binary into the secondary partition.</div>
  </form>

    <h3>Firmware Update (GitHub & URL)</h3>
  <form id='repoForm'>
    <label>GitHub Repository (Owner/Repo)</label>
    <input type='text' id='ghRepo' name='gh_repo' value=')" + escapeHtml(config.m_githubRepo) + R"(' placeholder='owner/repo'>
    
    <label class='checkbox-label'>
      <input type='checkbox' id='ghUpdateCheck' )" + (config.m_githubAutoCheck ? "checked" : "") + R"(>
      Automatisch auf Updates prüfen
    </label>

    <label class='checkbox-label'>
      <input type='checkbox' id='ghUpdate' )" + (config.m_githubAutoUpdate ? "checked" : "") + R"(>
      Automatisch Updates installieren
    </label>

    <label class='checkbox-label'>
      <input type='checkbox' id='ghPre' )" + (config.m_githubIncludePrerelease ? "checked" : "") + R"(>
      Prerelease einschließen
    </label>
    
    <label class='checkbox-label'>
      <input type='checkbox' id='ghNightly' )" + (config.m_githubIncludeNightly ? "checked" : "") + R"(>
      Nightlys einschließen
    </label>

    <div style='display:flex; gap:10px; margin-top:15px;'>
      <button type='button' style='margin-top:0;' onclick='saveRepoSettings()'>Repo speichern</button>
      <button type='button' class='secondary' style='margin-top:0;' id='checkBtn' onclick='checkForUpdates()'>Auf Updates prüfen</button>
    </div>
  </form>

  <div id='updateStatus' style='margin-top:15px;'></div>

  <form id='pullForm' action='/pull_update' method='POST' style='margin-top:20px;'>
    <label>Ausgewählte Firmware-URL</label>
    <input type='text' id='firmwareUrl' name='url' placeholder='https://.../firmware.bin'>
    <button type='submit' class='secondary' id='installBtn'>Pull Update manuell starten</button>
  </form>
</div>

<script>
)" + buildRebootPollScript() + R"(
function uploadFile() {
  const file = document.getElementById('fileInput').files[0];
  if (!file) return;
  
  if (file.name.toLowerCase().includes('factory')) {
    alert('Fehler: Die Datei "' + file.name + '" ist ein factory.bin Image und darf nicht per OTA geflasht werden!');
    return;
  }
  if (file.size > 1572864) {
    alert('Fehler: Die Datei ist mit ' + (file.size / (1024*1024)).toFixed(2) + ' MB zu gross fuer die OTA-Partition (max. 1.5 MB)!');
    return;
  }
  
  if (!confirm('Flash firmware ' + file.name + ' now?')) return;

  document.body.innerHTML =
    "<div class='card'>" +
    "<h2 id='otaHeading'>Uploading Firmware...</h2>" +
    "<div class='status-row'>" +
    "<div id='rebootSpinner' class='spinner'></div>" +
    "<p id='rebootStatus' style='margin:0;'>Uploading firmware... 0%</p>" +
    "</div>" +
    "<div id='otaProgressWrap' class='progress-wrap'>" +
    "<div class='progress-track'><div id='otaProgressBar' class='progress-fill'></div></div>" +
    "<div id='otaProgressText' class='progress-label'>0%</div>" +
    "</div>" +
    "<p id='otaInfo' class='info'>Please do not power off or disconnect the device during the update.</p>" +
    "<p id='rebootHint' class='info' style='display:none;'>Taking longer than expected. If the IP address changed, open the device at its new address.</p>" +
    "<p class='info' style='margin-top:15px;'><a href='/'>Back to Main Page</a></p>" +
    "</div>";

  const showUploadError = function(msg) {
    const spinner = document.getElementById('rebootSpinner');
    const heading = document.getElementById('otaHeading');
    const bar = document.getElementById('otaProgressBar');
    const txt = document.getElementById('otaProgressText');
    const st = document.getElementById('rebootStatus');
    if (spinner) spinner.style.display = 'none';
    if (heading) heading.textContent = 'Flash Failed!';
    if (bar) bar.style.background = '#c0392b';
    if (txt) txt.style.color = '#c0392b';
    if (st) {
      st.style.color = '#c0392b';
      st.style.fontWeight = 'bold';
      st.textContent = msg;
    }
  };

  const xhr = new XMLHttpRequest();
  xhr.open('POST', '/update', true);
  xhr.setRequestHeader('Content-Type', 'application/octet-stream');
  xhr.upload.onprogress = function(e) {
    if (e.lengthComputable && e.total > 0) {
      const pct = Math.max(0, Math.min(100, Math.round((e.loaded / e.total) * 100)));
      const bar = document.getElementById('otaProgressBar');
      const txt = document.getElementById('otaProgressText');
      const st = document.getElementById('rebootStatus');
      if (bar) bar.style.width = pct + '%';
      if (txt) txt.textContent = pct + '%';
      if (st) st.textContent = 'Uploading firmware... ' + pct + '%';
    }
  };
  xhr.onload = function() {
    if (xhr.status === 200) {
      const heading = document.getElementById('otaHeading');
      const bar = document.getElementById('otaProgressBar');
      const txt = document.getElementById('otaProgressText');
      const st = document.getElementById('rebootStatus');
      const info = document.getElementById('otaInfo');
      if (heading) heading.textContent = 'Flash Successful!';
      if (bar) bar.style.width = '100%';
      if (txt) txt.textContent = '100%';
      if (st) st.textContent = 'Rebooting ESP... Waiting for device to come back online.';
      if (info) info.textContent = 'This page will automatically return to the main page once the device is back online.';
      startRebootPolling(")" + escapeJson(bootId) + R"(", false);
    } else {
      showUploadError('Flash failed: ' + (xhr.responseText || ('HTTP ' + xhr.status)));
    }
  };
  xhr.onerror = function() {
    showUploadError('Flash failed: Connection error during upload.');
  };
  xhr.send(file);
}
function saveRepoSettings() {
  const repo = document.getElementById('ghRepo').value.trim();
  const autoCheck = document.getElementById('ghUpdateCheck').checked ? '1' : '0';
  const autoUpdate = document.getElementById('ghUpdate').checked ? '1' : '0';
  const pre = document.getElementById('ghPre').checked ? '1' : '0';
  const nightly = document.getElementById('ghNightly').checked ? '1' : '0';

  const body = 'gh_repo=' + encodeURIComponent(repo) + 
               '&gh_auto_check=' + autoCheck + 
               '&gh_auto_update=' + autoUpdate + 
               '&gh_pre=' + pre + 
               '&gh_nightly=' + nightly;

  fetch('/save_repo', {
    method: 'POST',
    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
    body: body
  }).then(r => {
    if (r.ok) alert('Repository-Einstellungen gespeichert!');
    else alert('Fehler beim Speichern');
  }).catch(e => alert('Fehler: ' + e));
}

function checkForUpdates() {
  const repo = document.getElementById('ghRepo').value.trim();
  const includePre = document.getElementById('ghPre').checked;
  const includeNightly = document.getElementById('ghNightly').checked;
  const statusDiv = document.getElementById('updateStatus');
  const targetBin = ')" + targetBinName + R"(';
  const currentVersion = ')" + versionStr + R"(';

  if (!repo) {
    alert('Bitte gib ein Repository an');
    return;
  }

  statusDiv.innerHTML = '<div class="info">Prüfe GitHub Releases für <b>' + repo + '</b>...</div>';

  fetch('https://api.github.com/repos/' + repo + '/releases?per_page=10', {
    headers: { 'Accept': 'application/vnd.github.v3+json' }
  })
    .then(res => {
      if (!res.ok) throw new Error('HTTP ' + res.status);
      return res.json();
    })
    .then(releases => {
      let selectedRelease = null;
      let matchedAsset = null;

      for (const rel of releases) {
        if (rel.draft) continue;

        const isNightly = (rel.tag_name.indexOf('nightly') !== -1 || (rel.name && rel.name.indexOf('nightly') !== -1));
        if (isNightly && !includeNightly) continue;
        if (rel.prerelease && !isNightly && !includePre) continue;

        if (rel.assets && Array.isArray(rel.assets)) {
          for (const asset of rel.assets) {
            if (asset.name === targetBin) {
              selectedRelease = rel;
              matchedAsset = asset;
              break;
            }
          }
        }
        if (selectedRelease) break;
      }

      if (!selectedRelease || !matchedAsset) {
        statusDiv.innerHTML = '<div style="color:orange;">Kein passendes Release mit ' + targetBin + ' gefunden.</div>';
        return;
      }

      const releaseVer = selectedRelease.tag_name;
      const downloadUrl = matchedAsset.browser_download_url;

      document.getElementById('firmwareUrl').value = downloadUrl;

      const isNewer = (releaseVer !== currentVersion);
      let html = '<div style="background:#e8f4fd; border:1px solid #b6d4fe; padding:12px; border-radius:6px;">';
      html += '<strong>Gefunden: ' + (selectedRelease.name || releaseVer) + '</strong> (' + releaseVer + ')<br>';
      if (isNewer) {
        html += '<span style="color:green; font-weight:bold;">Neues Update verfügbar!</span> (Aktuell: ' + currentVersion + ')<br>';
        html += '<button type="button" class="secondary" style="margin-top:10px;" onclick="document.getElementById(\'pullForm\').submit();">🚀 Jetzt auf ' + releaseVer + ' aktualisieren</button>';
      } else {
        html += '<span style="color:#555;">Firmware ist bereits aktuell (' + currentVersion + ').</span>';
      }
      html += '</div>';
      statusDiv.innerHTML = html;
    })
    .catch(err => {
      statusDiv.innerHTML = '<div style="color:red;">Fehler bei Update-Prüfung: ' + err.message + '</div>';
    });
}
</script>
</body></html>)";

    return html;
}

void WebUiHelper::applyConfigFormParams(const std::map<std::string, std::string> &params, ConfigManager &config)
{
    auto it = params.find("wifi_ssid");
    if (it != params.end())
    {
        config.m_wifiSsid = it->second;
    }

    // Preserve stored WiFi password when the field is omitted or submitted empty
    it = params.find("wifi_pass");
    if (it != params.end() && !it->second.empty())
    {
        config.m_wifiPassword = it->second;
    }

    it = params.find("mqtt_server");
    if (it != params.end())
    {
        config.m_mqttServer = it->second;
    }

    it = params.find("mqtt_port");
    if (it != params.end())
    {
        config.m_mqttPort = static_cast<uint16_t>(std::atoi(it->second.c_str()));
    }

    // Clearing mqtt_user also clears mqtt_pass so switching to an unauthenticated broker is possible
    bool mqttUserCleared = false;
    it = params.find("mqtt_user");
    if (it != params.end())
    {
        config.m_mqttUser = it->second;
        if (config.m_mqttUser.empty())
        {
            config.m_mqttPassword.clear();
            mqttUserCleared = true;
        }
    }

    // Preserve stored MQTT password when the field is omitted or submitted empty (unless user was cleared)
    it = params.find("mqtt_pass");
    if (!mqttUserCleared && it != params.end() && !it->second.empty())
    {
        config.m_mqttPassword = it->second;
    }

    it = params.find("mqtt_topic");
    if (it != params.end())
    {
        config.m_mqttTopic = it->second;
    }

    it = params.find("read_interval_s");
    if (it != params.end())
    {
        config.m_readIntervalSeconds = static_cast<uint32_t>(std::atoi(it->second.c_str()));
    }

    it = params.find("dummy_mode");
    config.m_dummyMode = (it != params.end() && it->second == "1");
}
