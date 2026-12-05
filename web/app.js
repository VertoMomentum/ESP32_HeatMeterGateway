(function () {
  'use strict';

  var MAX_OTA_FILE_BYTES = 1572864;
  var POLL_INTERVAL_MS = 2000;
  var POLL_TIMEOUT_MS = 2500;

  var deviceState = {
    version: '',
    targetBin: '',
    bootId: ''
  };

  function getEl(id) {
    return document.getElementById(id);
  }

  function getPasswordPlaceholder(isSet) {
    return isSet ? 'Saved (leave empty to keep)' : 'Not set';
  }

  function setStatusText(text, isError) {
    var statusEl = getEl('rebootStatus');
    if (!statusEl) {
      return;
    }
    statusEl.textContent = text;
    if (isError) {
      statusEl.classList.add('status-error');
    } else {
      statusEl.classList.remove('status-error');
    }
  }

  function setProgress(percent, isError) {
    var clamped = Math.max(0, Math.min(100, Math.round(percent)));
    var barEl = getEl('otaProgressBar');
    var textEl = getEl('otaProgressText');

    if (barEl) {
      barEl.style.width = clamped + '%';
      if (isError) {
        barEl.classList.add('error');
      } else {
        barEl.classList.remove('error');
      }
    }
    if (textEl) {
      textEl.textContent = clamped + '%';
      if (isError) {
        textEl.classList.add('error');
      } else {
        textEl.classList.remove('error');
      }
    }
  }

  function showStatusView(options) {
    var mainView = getEl('mainView');
    var statusView = getEl('statusView');
    var headingEl = getEl('statusHeading');
    var spinnerEl = getEl('rebootSpinner');
    var progressWrap = getEl('otaProgressWrap');
    var infoEl = getEl('statusInfo');
    var hintEl = getEl('rebootHint');

    if (mainView) {
      mainView.classList.add('hidden');
    }
    if (statusView) {
      statusView.classList.remove('hidden');
    }
    if (headingEl) {
      headingEl.textContent = options.heading || 'Working...';
    }
    if (spinnerEl) {
      spinnerEl.classList.remove('hidden');
    }

    setStatusText(options.message || 'Please wait...', false);

    if (progressWrap) {
      if (options.showProgress) {
        progressWrap.classList.remove('hidden');
        setProgress(0, false);
      } else {
        progressWrap.classList.add('hidden');
      }
    }
    if (infoEl) {
      infoEl.textContent = options.info || '';
    }
    if (hintEl) {
      hintEl.textContent = options.hint || '';
      hintEl.classList.add('hidden');
    }
  }

  function showStatusError(heading, message, progressPercent) {
    var headingEl = getEl('statusHeading');
    var spinnerEl = getEl('rebootSpinner');
    var barEl = getEl('otaProgressBar');
    var textEl = getEl('otaProgressText');

    if (spinnerEl) {
      spinnerEl.classList.add('hidden');
    }
    if (heading && headingEl) {
      headingEl.textContent = heading;
    }
    if (typeof progressPercent === 'number') {
      setProgress(progressPercent, true);
    } else {
      if (barEl) {
        barEl.classList.add('error');
      }
      if (textEl) {
        textEl.classList.add('error');
      }
    }
    setStatusText(message, true);
  }

  function startRebootPolling(initialBootId, isPullUpdate) {
    var hintEl = getEl('rebootHint');
    var hasDisconnected = false;
    var attempts = 0;
    var hintThreshold = isPullUpdate ? 60 : 15;

    function redirectHome() {
      setStatusText('Device is back online! Redirecting to main page...', false);
      window.location.replace('/');
    }

    function scheduleNext() {
      attempts++;
      if (hintEl && attempts >= hintThreshold) {
        hintEl.classList.remove('hidden');
      }
      window.setTimeout(pollStatus, POLL_INTERVAL_MS);
    }

    function pollStatus() {
      var xhr = new XMLHttpRequest();
      xhr.open('GET', '/status?_=' + Date.now(), true);
      xhr.timeout = POLL_TIMEOUT_MS;

      xhr.onload = function () {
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
              var errMsg = 'Firmware update failed' + (data.otaError ? ': ' + data.otaError : '.');
              var errPct = (typeof data.otaProgress === 'number') ? data.otaProgress : undefined;
              showStatusError('Firmware Update Failed', errMsg, errPct);
              return;
            }
            if (data.otaState === 'updating') {
              var pct = (typeof data.otaProgress === 'number') ? Math.max(0, Math.min(100, Math.round(data.otaProgress))) : 0;
              setProgress(pct, false);
              setStatusText('Downloading and flashing firmware... ' + pct + '%', false);
            } else if (data.otaState === 'rebooting') {
              if (isPullUpdate) {
                setProgress(100, false);
              }
              setStatusText(
                isPullUpdate ? 'Firmware flashed (100%). Restarting ESP...' : 'Restarting ESP...',
                false
              );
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

      xhr.onerror = function () {
        hasDisconnected = true;
        setStatusText('ESP is restarting... Waiting for device to come back online...', false);
        scheduleNext();
      };

      xhr.ontimeout = function () {
        hasDisconnected = true;
        setStatusText('ESP is restarting... Waiting for device to come back online...', false);
        scheduleNext();
      };

      xhr.send();
    }

    window.setTimeout(pollStatus, POLL_INTERVAL_MS);
  }

  function applyConfigToUi(config) {
    deviceState.version = config.version || '';
    deviceState.targetBin = config.targetBin || '';
    deviceState.bootId = config.bootId || '';

    var fwVersion = getEl('fwVersion');
    var fwBuild = getEl('fwBuild');
    var runningSlot = getEl('runningSlot');

    if (fwVersion) {
      fwVersion.textContent = config.version || 'unknown';
    }
    if (fwBuild) {
      fwBuild.textContent = config.buildInfo || 'unknown';
    }
    if (runningSlot) {
      runningSlot.textContent = config.runningSlot || 'unknown';
    }

    getEl('wifiSsid').value = config.wifiSsid || '';
    getEl('wifiPass').value = '';
    getEl('wifiPass').placeholder = getPasswordPlaceholder(Boolean(config.wifiPasswordSet));

    getEl('mqttServer').value = config.mqttServer || '';
    getEl('mqttPort').value = (config.mqttPort !== undefined && config.mqttPort !== null) ? String(config.mqttPort) : '';
    getEl('mqttUser').value = config.mqttUser || '';
    getEl('mqttPass').value = '';
    getEl('mqttPass').placeholder = getPasswordPlaceholder(Boolean(config.mqttPasswordSet));
    getEl('mqttTopic').value = config.mqttTopic || '';
    getEl('readInterval').value = (config.readIntervalSeconds !== undefined && config.readIntervalSeconds !== null)
      ? String(config.readIntervalSeconds)
      : '';
    getEl('dummyMode').checked = Boolean(config.dummyMode);

    getEl('ghRepo').value = config.githubRepo || '';
    getEl('ghUpdateCheck').checked = Boolean(config.githubAutoCheck);
    getEl('ghUpdate').checked = Boolean(config.githubAutoUpdate);
    getEl('ghPre').checked = Boolean(config.githubIncludePrerelease);
    getEl('ghNightly').checked = Boolean(config.githubIncludeNightly);
  }

  function loadConfig() {
    var loadErrorEl = getEl('loadError');
    if (loadErrorEl) {
      loadErrorEl.classList.add('hidden');
    }

    fetch('/api/config?_=' + Date.now(), { cache: 'no-store' })
      .then(function (response) {
        if (!response.ok) {
          throw new Error('HTTP ' + response.status);
        }
        return response.json();
      })
      .then(function (config) {
        applyConfigToUi(config);
      })
      .catch(function (err) {
        if (loadErrorEl) {
          loadErrorEl.textContent = 'Failed to load device configuration: ' + err.message;
          loadErrorEl.classList.remove('hidden');
        }
      });
  }

  function handleSaveConfig(event) {
    event.preventDefault();

    var saveBtn = getEl('saveConfigBtn');
    if (saveBtn) {
      saveBtn.disabled = true;
    }

    var params = new URLSearchParams();
    params.set('wifi_ssid', getEl('wifiSsid').value);
    params.set('wifi_pass', getEl('wifiPass').value);
    params.set('mqtt_server', getEl('mqttServer').value);
    params.set('mqtt_port', getEl('mqttPort').value);
    params.set('mqtt_user', getEl('mqttUser').value);
    params.set('mqtt_pass', getEl('mqttPass').value);
    params.set('mqtt_topic', getEl('mqttTopic').value);
    params.set('read_interval_s', getEl('readInterval').value);
    if (getEl('dummyMode').checked) {
      params.set('dummy_mode', '1');
    }

    fetch('/save', {
      method: 'POST',
      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
      body: params.toString()
    })
      .then(function (response) {
        if (!response.ok) {
          return response.text().then(function (text) {
            throw new Error(text || ('HTTP ' + response.status));
          });
        }
        return response.text();
      })
      .then(function (bodyText) {
        var bootId = deviceState.bootId;
        try {
          var parsed = JSON.parse(bodyText);
          if (parsed && parsed.bootId) {
            bootId = parsed.bootId;
          }
        } catch (e) {
          // Fallback to bootId loaded from /api/config
        }

        showStatusView({
          heading: 'Configuration Saved!',
          message: 'Restarting ESP... Waiting for device to come back online.',
          info: 'This page will automatically return to the main page once the device is back online.',
          hint: 'Taking longer than expected. If you changed Wi-Fi settings, reconnect to your network and open the device at its new IP address.',
          showProgress: false
        });
        startRebootPolling(bootId, false);
      })
      .catch(function (err) {
        if (saveBtn) {
          saveBtn.disabled = false;
        }
        window.alert('Failed to save configuration: ' + err.message);
      });
  }

  function handlePushUpload() {
    var fileInput = getEl('fileInput');
    var file = fileInput && fileInput.files ? fileInput.files[0] : null;
    if (!file) {
      return;
    }

    if (file.name.toLowerCase().indexOf('factory') !== -1) {
      window.alert('Error: The file "' + file.name + '" is a factory.bin image and must not be flashed via OTA!');
      fileInput.value = '';
      return;
    }

    if (file.size > MAX_OTA_FILE_BYTES) {
      window.alert(
        'Error: The file size (' +
        (file.size / (1024 * 1024)).toFixed(2) +
        ' MB) exceeds the OTA partition limit (max. 1.5 MB)!'
      );
      fileInput.value = '';
      return;
    }

    if (!window.confirm('Flash firmware ' + file.name + ' now?')) {
      fileInput.value = '';
      return;
    }

    showStatusView({
      heading: 'Uploading Firmware...',
      message: 'Uploading firmware... 0%',
      info: 'Please do not power off or disconnect the device during the update.',
      hint: 'Taking longer than expected. If the IP address changed, open the device at its new address.',
      showProgress: true
    });

    var xhr = new XMLHttpRequest();
    xhr.open('POST', '/update', true);
    xhr.setRequestHeader('Content-Type', 'application/octet-stream');

    xhr.upload.onprogress = function (event) {
      if (event.lengthComputable && event.total > 0) {
        var pct = Math.max(0, Math.min(100, Math.round((event.loaded / event.total) * 100)));
        setProgress(pct, false);
        setStatusText('Uploading firmware... ' + pct + '%', false);
      }
    };

    xhr.onload = function () {
      if (xhr.status === 200) {
        var headingEl = getEl('statusHeading');
        var infoEl = getEl('statusInfo');
        if (headingEl) {
          headingEl.textContent = 'Flash Successful!';
        }
        setProgress(100, false);
        setStatusText('Rebooting ESP... Waiting for device to come back online.', false);
        if (infoEl) {
          infoEl.textContent = 'This page will automatically return to the main page once the device is back online.';
        }
        startRebootPolling(deviceState.bootId, false);
      } else {
        showStatusError('Flash Failed!', 'Flash failed: ' + (xhr.responseText || ('HTTP ' + xhr.status)));
      }
    };

    xhr.onerror = function () {
      showStatusError('Flash Failed!', 'Flash failed: Connection error during upload.');
    };

    xhr.send(file);
  }

  function handleSaveRepo() {
    var repo = getEl('ghRepo').value.trim();
    var params = new URLSearchParams();
    params.set('gh_repo', repo);
    params.set('gh_auto_check', getEl('ghUpdateCheck').checked ? '1' : '0');
    params.set('gh_auto_update', getEl('ghUpdate').checked ? '1' : '0');
    params.set('gh_pre', getEl('ghPre').checked ? '1' : '0');
    params.set('gh_nightly', getEl('ghNightly').checked ? '1' : '0');

    fetch('/save_repo', {
      method: 'POST',
      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
      body: params.toString()
    })
      .then(function (response) {
        if (response.ok) {
          window.alert('Repository settings saved!');
        } else {
          window.alert('Error saving repository settings.');
        }
      })
      .catch(function (err) {
        window.alert('Error: ' + err.message);
      });
  }

  function startPullUpdate(url) {
    var trimmedUrl = (url || '').trim();
    if (!trimmedUrl) {
      window.alert('Please enter a firmware URL.');
      return;
    }

    var installBtn = getEl('installBtn');
    if (installBtn) {
      installBtn.disabled = true;
    }

    var params = new URLSearchParams();
    params.set('url', trimmedUrl);

    fetch('/pull_update', {
      method: 'POST',
      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
      body: params.toString()
    })
      .then(function (response) {
        return response.text().then(function (text) {
          if (!response.ok) {
            throw new Error(text || ('HTTP ' + response.status));
          }
          return text;
        });
      })
      .then(function (bodyText) {
        var bootId = deviceState.bootId;
        try {
          var parsed = JSON.parse(bodyText);
          if (parsed && parsed.bootId) {
            bootId = parsed.bootId;
          }
        } catch (e) {
          // Fallback to bootId loaded from /api/config
        }

        showStatusView({
          heading: 'Pull Update Started!',
          message: 'Downloading and flashing firmware in the background...',
          info: 'Check Telnet log for real-time progress. This page will automatically return to the main page once the update and reboot are complete.',
          hint: 'Still waiting for update and reboot. Check Telnet logs or return to the main page manually.',
          showProgress: true
        });
        startRebootPolling(bootId, true);
      })
      .catch(function (err) {
        if (installBtn) {
          installBtn.disabled = false;
        }
        window.alert('Failed to start pull update: ' + err.message);
      });
  }

  function handlePullUpdate(event) {
    event.preventDefault();
    startPullUpdate(getEl('firmwareUrl').value);
  }

  function clearElement(element) {
    while (element.firstChild) {
      element.removeChild(element.firstChild);
    }
  }

  function renderStatusMessage(container, className, text) {
    clearElement(container);
    var div = document.createElement('div');
    div.className = className;
    div.textContent = text;
    container.appendChild(div);
  }

  function handleCheckForUpdates() {
    var repo = getEl('ghRepo').value.trim();
    var includePre = getEl('ghPre').checked;
    var includeNightly = getEl('ghNightly').checked;
    var statusDiv = getEl('updateStatus');
    var targetBin = deviceState.targetBin;
    var currentVersion = deviceState.version;

    if (!repo) {
      window.alert('Please enter a repository.');
      return;
    }

    clearElement(statusDiv);
    var loadingDiv = document.createElement('div');
    loadingDiv.className = 'info';
    loadingDiv.appendChild(document.createTextNode('Checking GitHub releases for '));
    var repoStrong = document.createElement('b');
    repoStrong.textContent = repo;
    loadingDiv.appendChild(repoStrong);
    loadingDiv.appendChild(document.createTextNode('...'));
    statusDiv.appendChild(loadingDiv);

    fetch('https://api.github.com/repos/' + repo + '/releases?per_page=10', {
      headers: { Accept: 'application/vnd.github.v3+json' }
    })
      .then(function (response) {
        if (!response.ok) {
          throw new Error('HTTP ' + response.status);
        }
        return response.json();
      })
      .then(function (releases) {
        var selectedRelease = null;
        var matchedAsset = null;

        for (var i = 0; i < releases.length; i++) {
          var rel = releases[i];
          if (rel.draft) {
            continue;
          }

          var tagName = rel.tag_name || '';
          var relName = rel.name || '';
          var isNightly = (tagName.indexOf('nightly') !== -1 || relName.indexOf('nightly') !== -1);
          if (isNightly && !includeNightly) {
            continue;
          }
          if (rel.prerelease && !isNightly && !includePre) {
            continue;
          }

          if (rel.assets && Array.isArray(rel.assets)) {
            for (var j = 0; j < rel.assets.length; j++) {
              if (rel.assets[j].name === targetBin) {
                selectedRelease = rel;
                matchedAsset = rel.assets[j];
                break;
              }
            }
          }
          if (selectedRelease) {
            break;
          }
        }

        if (!selectedRelease || !matchedAsset) {
          renderStatusMessage(
            statusDiv,
            'alert alert-warning',
            'No matching release found with ' + targetBin + '.'
          );
          return;
        }

        var releaseVer = selectedRelease.tag_name;
        var downloadUrl = matchedAsset.browser_download_url;
        getEl('firmwareUrl').value = downloadUrl;

        var isNewer = (releaseVer !== currentVersion);
        clearElement(statusDiv);

        var box = document.createElement('div');
        box.className = 'release-box';

        var titleEl = document.createElement('strong');
        titleEl.textContent = 'Found: ' + (selectedRelease.name || releaseVer);
        box.appendChild(titleEl);
        box.appendChild(document.createTextNode(' (' + releaseVer + ')'));
        box.appendChild(document.createElement('br'));

        if (isNewer) {
          var newSpan = document.createElement('span');
          newSpan.className = 'release-new';
          newSpan.textContent = 'New update available!';
          box.appendChild(newSpan);
          box.appendChild(document.createTextNode(' (Current: ' + currentVersion + ')'));
          box.appendChild(document.createElement('br'));

          var updateBtn = document.createElement('button');
          updateBtn.type = 'button';
          updateBtn.className = 'secondary';
          updateBtn.textContent = 'Update to ' + releaseVer + ' now';
          updateBtn.addEventListener('click', function () {
            startPullUpdate(downloadUrl);
          });
          box.appendChild(updateBtn);
        } else {
          var upToDateSpan = document.createElement('span');
          upToDateSpan.className = 'release-current';
          upToDateSpan.textContent = 'Firmware is already up to date (' + currentVersion + ').';
          box.appendChild(upToDateSpan);
        }

        statusDiv.appendChild(box);
      })
      .catch(function (err) {
        renderStatusMessage(statusDiv, 'alert alert-error', 'Update check failed: ' + err.message);
      });
  }

  document.addEventListener('DOMContentLoaded', function () {
    getEl('configForm').addEventListener('submit', handleSaveConfig);
    getEl('fileInput').addEventListener('change', handlePushUpload);
    getEl('saveRepoBtn').addEventListener('click', handleSaveRepo);
    getEl('checkBtn').addEventListener('click', handleCheckForUpdates);
    getEl('pullForm').addEventListener('submit', handlePullUpdate);

    loadConfig();
  });
})();
