(function () {
  "use strict";

  /* Вбудований офлайн-довідник населених пунктів України (002-location-config: FR-001, FR-002, FR-009) */
  const UA_SETTLEMENTS = [
    { name: "Біла Церква", lat: 49.7956, lon: 30.1167 },
    { name: "Бердянськ", lat: 46.7598, lon: 36.7989 },
    { name: "Бориспіль", lat: 50.3516, lon: 30.9508 },
    { name: "Бровари", lat: 50.5114, lon: 30.7903 },
    { name: "Буча", lat: 50.5434, lon: 30.2120 },
    { name: "Вінниця", lat: 49.2331, lon: 28.4682 },
    { name: "Дніпро", lat: 48.4647, lon: 35.0462 },
    { name: "Донецьк", lat: 48.0159, lon: 37.8028 },
    { name: "Дрогобич", lat: 49.3500, lon: 23.5000 },
    { name: "Житомир", lat: 50.2547, lon: 28.6587 },
    { name: "Запоріжжя", lat: 47.8388, lon: 35.1396 },
    { name: "Івано-Франківськ", lat: 48.9226, lon: 24.7111 },
    { name: "Ізмаїл", lat: 45.3500, lon: 28.8333 },
    { name: "Ірпінь", lat: 50.5218, lon: 30.2506 },
    { name: "Кам'янець-Подільський", lat: 48.6788, lon: 26.5852 },
    { name: "Кам'янське", lat: 48.5231, lon: 34.6136 },
    { name: "Київ", lat: 50.4501, lon: 30.5234 },
    { name: "Ковель", lat: 51.2167, lon: 24.7167 },
    { name: "Коломия", lat: 48.5306, lon: 25.0403 },
    { name: "Конотоп", lat: 51.2400, lon: 33.2000 },
    { name: "Краматорськ", lat: 48.7386, lon: 37.5842 },
    { name: "Кременчук", lat: 49.0685, lon: 33.4204 },
    { name: "Кривий Ріг", lat: 47.9105, lon: 33.3918 },
    { name: "Кропивницький", lat: 48.5079, lon: 32.2623 },
    { name: "Луганськ", lat: 48.5740, lon: 39.3078 },
    { name: "Луцьк", lat: 50.7472, lon: 25.3254 },
    { name: "Львів", lat: 49.8397, lon: 24.0297 },
    { name: "Маріуполь", lat: 47.0971, lon: 37.5434 },
    { name: "Мелітополь", lat: 46.8489, lon: 35.3653 },
    { name: "Миколаїв", lat: 46.9750, lon: 31.9946 },
    { name: "Мукачево", lat: 48.4414, lon: 22.7178 },
    { name: "Нікополь", lat: 47.5719, lon: 34.3964 },
    { name: "Одеса", lat: 46.4825, lon: 30.7233 },
    { name: "Олександрія", lat: 48.6667, lon: 33.1167 },
    { name: "Павлоград", lat: 48.5342, lon: 35.8700 },
    { name: "Полтава", lat: 49.5883, lon: 34.5514 },
    { name: "Рівне", lat: 50.6199, lon: 26.2516 },
    { name: "Севастополь", lat: 44.6166, lon: 33.5254 },
    { name: "Сімферополь", lat: 44.9521, lon: 34.1024 },
    { name: "Слов'янськ", lat: 48.8533, lon: 37.6250 },
    { name: "Суми", lat: 50.9077, lon: 34.7981 },
    { name: "Тернопіль", lat: 49.5535, lon: 25.5948 },
    { name: "Ужгород", lat: 48.6208, lon: 22.2879 },
    { name: "Умань", lat: 48.7484, lon: 30.2218 },
    { name: "Харків", lat: 49.9935, lon: 36.2304 },
    { name: "Херсон", lat: 46.6354, lon: 32.6169 },
    { name: "Хмельницький", lat: 49.4230, lon: 26.9871 },
    { name: "Черкаси", lat: 49.4444, lon: 32.0598 },
    { name: "Чернівці", lat: 48.2915, lon: 25.9403 },
    { name: "Чернігів", lat: 51.4982, lon: 31.2893 },
    { name: "Шостка", lat: 51.8631, lon: 33.4697 }
  ];

  const MANUAL_CITY_VALUE = "__manual__";

  const fsmBadge = document.getElementById("fsm-badge");
  const errorBanner = document.getElementById("error-banner");

  const sensorStatusBadge = document.getElementById("sensor-status-badge");
  const sensorLowVoltageAlert = document.getElementById("sensor-low-voltage-alert");
  const sensorTempValue = document.getElementById("sensor-temp-value");
  const sensorRhValue = document.getElementById("sensor-rh-value");
  const sensorLastOkEl = document.getElementById("sensor-last-ok");
  const sensorCountersEl = document.getElementById("sensor-counters");
  const sensorIdsEl = document.getElementById("sensor-ids");
  const sensorVoltageStatusEl = document.getElementById("sensor-voltage-status");

  const dispStatusBadge = document.getElementById("disp-status-badge");
  const dispActiveScreenEl = document.getElementById("disp-active-screen");
  const dispTouchStatusEl = document.getElementById("disp-touch-status");
  const dispActionFeedback = document.getElementById("disp-action-feedback");
  const dispModeInfoEl = document.getElementById("disp-mode-info");
  const dispCountersEl = document.getElementById("disp-counters");
  const dispLastRefreshEl = document.getElementById("disp-last-refresh");
  const dispTouchDiagEl = document.getElementById("disp-touch-diag");
  const dispTouchLastEl = document.getElementById("disp-touch-last");
  const btnDispRefresh = document.getElementById("btn-disp-refresh");
  const btnDispSleepToggle = document.getElementById("btn-disp-sleep-toggle");
  const btnDispReinit = document.getElementById("btn-disp-reinit");
  const btnDispExitTest = document.getElementById("btn-disp-exit-test");
  const btnDispScreens = document.querySelectorAll(".btn-disp-screen");
  const btnDispTests = document.querySelectorAll(".btn-disp-test");
  let dispIsSleeping = false;
  const staConnectedEl = document.getElementById("sta-connected");
  const staSsidEl = document.getElementById("sta-ssid");
  const staIpEl = document.getElementById("sta-ip");
  const mdnsLinkEl = document.getElementById("mdns-link");
  const staRssiEl = document.getElementById("sta-rssi");
  const apSsidEl = document.getElementById("ap-ssid");
  const apIpEl = document.getElementById("ap-ip");
  const apClientsEl = document.getElementById("ap-clients");
  const apChannelEl = document.getElementById("ap-channel");
  const sysUptimeEl = document.getElementById("sys-uptime");
  const sysHeapEl = document.getElementById("sys-heap");
  const sysMinHeapEl = document.getElementById("sys-min-heap");

  const btnRefresh = document.getElementById("btn-refresh-status");
  const btnScan = document.getElementById("btn-scan");
  const scanContainer = document.getElementById("scan-results-container");
  const scanList = document.getElementById("scan-list");

  const formSta = document.getElementById("form-sta-connect");
  const inputStaSsid = document.getElementById("input-sta-ssid");
  const inputStaPass = document.getElementById("input-sta-password");
  const staFeedback = document.getElementById("sta-form-feedback");
  const btnStaSubmit = document.getElementById("btn-sta-submit");

  const formLocation = document.getElementById("form-location");
  const selectUaCity = document.getElementById("select-ua-city");
  const inputLocName = document.getElementById("input-loc-name");
  const inputLocLat = document.getElementById("input-loc-lat");
  const inputLocLon = document.getElementById("input-loc-lon");
  const locStatusBadge = document.getElementById("loc-status-badge");
  const locFeedback = document.getElementById("loc-form-feedback");
  const btnLocSubmit = document.getElementById("btn-loc-submit");

  const locOnlineBadge = document.getElementById("loc-online-badge");
  const locSearchInput = document.getElementById("loc-search-input");
  const locSearchBtn = document.getElementById("loc-search-btn");
  const locSearchHint = document.getElementById("loc-search-hint");
  const locSearchFeedback = document.getElementById("loc-search-feedback");
  const locSearchResults = document.getElementById("loc-search-results");

  const formAp = document.getElementById("form-ap-password");
  const inputApPass = document.getElementById("input-ap-password");
  const apFeedback = document.getElementById("ap-form-feedback");
  const btnApSubmit = document.getElementById("btn-ap-submit");
  const btnFactoryReset = document.getElementById("btn-factory-reset");

  let locFormDirty = false;
  let onlineSearchAvailable = false;
  let onlineSearchInFlight = false;

  function showAlert(el, message, isError) {
    el.textContent = message;
    el.className = "alert " + (isError ? "alert-error" : "alert-success");
  }

  function hideAlert(el) {
    el.textContent = "";
    el.className = "alert hidden";
  }

  function getUtf8ByteLength(str) {
    if (typeof TextEncoder !== "undefined") {
      return new TextEncoder().encode(str).length;
    }
    return unescape(encodeURIComponent(str)).length;
  }

  function initSettlementDropdown() {
    if (!selectUaCity) {
      return;
    }
    UA_SETTLEMENTS.forEach(function (city, idx) {
      const opt = document.createElement("option");
      opt.value = String(idx);
      opt.textContent = city.name + " (" + city.lat.toFixed(4) + ", " + city.lon.toFixed(4) + ")";
      selectUaCity.appendChild(opt);
    });
    const manualOpt = document.createElement("option");
    manualOpt.value = MANUAL_CITY_VALUE;
    manualOpt.textContent = "Інший населений пункт (ввести вручну)";
    selectUaCity.appendChild(manualOpt);
  }

  function findSettlementIndex(name, lat, lon) {
    for (let i = 0; i < UA_SETTLEMENTS.length; ++i) {
      const item = UA_SETTLEMENTS[i];
      if (item.name === name &&
          Math.abs(item.lat - lat) < 0.0005 &&
          Math.abs(item.lon - lon) < 0.0005) {
        return i;
      }
    }
    return -1;
  }

  function updateLocationBadge(configured, name) {
    if (!locStatusBadge) {
      return;
    }
    if (configured && name) {
      locStatusBadge.textContent = "Встановлено: " + name;
      locStatusBadge.className = "badge badge-success";
    } else {
      locStatusBadge.textContent = "Не налаштовано";
      locStatusBadge.className = "badge badge-neutral";
    }
  }

  function syncLocationFormFromStatus(loc) {
    if (!loc) {
      return;
    }
    updateLocationBadge(Boolean(loc.configured), loc.name);

    if (locFormDirty) {
      return;
    }

    if (loc.configured && loc.name) {
      const latNum = Number(loc.latitude);
      const lonNum = Number(loc.longitude);
      inputLocName.value = loc.name;
      inputLocLat.value = Number.isFinite(latNum) ? String(Number(latNum.toFixed(6))) : "0";
      inputLocLon.value = Number.isFinite(lonNum) ? String(Number(lonNum.toFixed(6))) : "0";

      const matchIdx = findSettlementIndex(loc.name, latNum, lonNum);
      selectUaCity.value = matchIdx >= 0 ? String(matchIdx) : MANUAL_CITY_VALUE;
    } else {
      selectUaCity.value = "";
      inputLocName.value = "";
      inputLocLat.value = "";
      inputLocLon.value = "";
    }
  }

  function formatUptime(seconds) {
    const s = Number(seconds) || 0;
    const h = Math.floor(s / 3600);
    const m = Math.floor((s % 3600) / 60);
    const rem = s % 60;
    if (h > 0) {
      return h + " год " + m + " хв " + rem + " с";
    }
    if (m > 0) {
      return m + " хв " + rem + " с";
    }
    return rem + " с";
  }

  function formatBytes(bytes) {
    const b = Number(bytes) || 0;
    return (b / 1024).toFixed(1) + " КБ (" + b + " Б)";
  }

  function updateSensorUi(sensor) {
    if (!sensorStatusBadge || !sensorTempValue || !sensorRhValue) {
      return;
    }

    if (!sensor) {
      sensorStatusBadge.textContent = "Недоступно";
      sensorStatusBadge.className = "badge badge-neutral";
      sensorTempValue.textContent = "--.- °C";
      sensorRhValue.textContent = "--.- %";
      return;
    }

    sensorStatusBadge.textContent = sensor.state_label || sensor.state || "Невідомо";
    if (sensor.state === "ok") {
      sensorStatusBadge.className = "badge badge-success";
    } else if (sensor.state === "uninitialized") {
      sensorStatusBadge.className = "badge badge-neutral";
    } else {
      sensorStatusBadge.className = "badge badge-error";
    }

    if (sensor.valid && Number.isFinite(Number(sensor.temp_c)) && Number.isFinite(Number(sensor.humidity_pct))) {
      sensorTempValue.textContent = Number(sensor.temp_c).toFixed(1) + " °C";
      sensorRhValue.textContent = Number(sensor.humidity_pct).toFixed(1) + " %";
    } else {
      sensorTempValue.textContent = "--.- °C";
      sensorRhValue.textContent = "--.- %";
    }

    if (sensorLowVoltageAlert) {
      if (sensor.low_voltage) {
        sensorLowVoltageAlert.classList.remove("hidden");
      } else {
        sensorLowVoltageAlert.classList.add("hidden");
      }
    }

    if (sensorLastOkEl) {
      if (sensor.last_ok_local_iso) {
        sensorLastOkEl.textContent = String(sensor.last_ok_local_iso).replace("T", " ");
      } else if (Number(sensor.last_ok_uptime_sec) > 0) {
        sensorLastOkEl.textContent = "uptime " + formatUptime(sensor.last_ok_uptime_sec);
      } else {
        sensorLastOkEl.textContent = "—";
      }
    }

    if (sensorCountersEl) {
      sensorCountersEl.textContent = String(sensor.ok_count ?? 0) + " / " + String(sensor.err_count ?? 0);
    }

    if (sensorIdsEl) {
      sensorIdsEl.textContent = (sensor.manufacturer_id || "0x0000") + " / " + (sensor.device_id || "0x0000");
    }

    if (sensorVoltageStatusEl) {
      sensorVoltageStatusEl.textContent = sensor.low_voltage ? "Низька (< 2.8 В)" : "Норма (> 2.8 В)";
    }
  }

  function updateDisplayUi(disp) {
    if (!dispStatusBadge) {
      return;
    }
    if (!disp) {
      dispStatusBadge.textContent = "Недоступно";
      dispStatusBadge.className = "badge badge-neutral";
      return;
    }

    dispStatusBadge.textContent = disp.state_label || disp.state || "Невідомо";
    if (disp.state === "ready") {
      dispStatusBadge.className = "badge badge-success";
    } else if (disp.state === "test" || disp.state === "sleep") {
      dispStatusBadge.className = "badge badge-warn";
    } else if (disp.state === "error") {
      dispStatusBadge.className = "badge badge-error";
    } else {
      dispStatusBadge.className = "badge badge-neutral";
    }

    dispIsSleeping = disp.state === "sleep";
    if (btnDispSleepToggle) {
      btnDispSleepToggle.textContent = dispIsSleeping ? "Пробудити" : "Сон";
    }

    if (dispActiveScreenEl) {
      let scr = disp.active_screen_label || disp.active_screen || "—";
      if (disp.active_screen === "test" && disp.test_pattern && disp.test_pattern !== "none") {
        scr += " (" + disp.test_pattern + ")";
      }
      dispActiveScreenEl.textContent = scr;
    }

    if (dispModeInfoEl) {
      dispModeInfoEl.textContent =
        String(disp.width || 400) + "×" + String(disp.height || 300) +
        ", альбомна (" + String(disp.power_mode || "—").toUpperCase() + ")";
    }

    if (dispCountersEl) {
      dispCountersEl.textContent = String(disp.refresh_count ?? 0) + " / " + String(disp.err_count ?? 0);
    }

    if (dispLastRefreshEl) {
      if (disp.last_refresh_local_iso) {
        dispLastRefreshEl.textContent = String(disp.last_refresh_local_iso).replace("T", " ");
      } else if (Number(disp.last_refresh_uptime_sec) > 0) {
        dispLastRefreshEl.textContent = "uptime " + formatUptime(disp.last_refresh_uptime_sec);
      } else {
        dispLastRefreshEl.textContent = "—";
      }
    }

    const tch = disp.touch;
    if (tch) {
      if (dispTouchStatusEl) {
        dispTouchStatusEl.textContent = tch.state_label || tch.state || "—";
      }
      if (dispTouchDiagEl) {
        dispTouchDiagEl.textContent =
          (tch.chip_id || "0x00") + " / " + String(tch.touch_count ?? 0) + " / " + String(tch.err_count ?? 0);
      }
      if (dispTouchLastEl) {
        if (Number(tch.touch_count) > 0) {
          const ts = tch.last_touch_local_iso
            ? String(tch.last_touch_local_iso).replace("T", " ")
            : ("uptime " + formatUptime(tch.last_touch_uptime_sec));
          dispTouchLastEl.textContent = "(" + String(tch.last_x) + ", " + String(tch.last_y) + ") • " + ts;
        } else {
          dispTouchLastEl.textContent = "—";
        }
      }
    }
  }

  async function sendDisplayAction(payload) {
    hideAlert(dispActionFeedback);
    try {
      const res = await fetch("/api/display/action", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(payload)
      });
      const data = await res.json();
      if (!res.ok) {
        showAlert(dispActionFeedback, data.message || "Помилка виконання команди дисплея.", true);
      } else {
        showAlert(dispActionFeedback, data.message || "Команду виконано.", false);
        setTimeout(fetchStatus, 350);
      }
    } catch (err) {
      showAlert(dispActionFeedback, "Не вдалося надіслати команду дисплея.", true);
    }
  }

  function updateFsmBadge(state, connected) {
    if (connected || state === "CONNECTED_STA") {
      fsmBadge.textContent = "Підключено до роутера (AP+STA)";
      fsmBadge.className = "badge badge-success";
    } else if (state === "CONNECTING" || state === "RECONNECT_BACKOFF") {
      fsmBadge.textContent = "Підключення до роутера…";
      fsmBadge.className = "badge badge-warn";
    } else {
      fsmBadge.textContent = "Точка доступу активна";
      fsmBadge.className = "badge badge-neutral";
    }
  }

  function updateInternetUi(internet) {
    if (!locOnlineBadge || !locSearchInput || !locSearchBtn) {
      return;
    }

    const available = Boolean(internet && internet.available);
    const checking = Boolean(internet && internet.checking);
    onlineSearchAvailable = available;

    if (available) {
      locOnlineBadge.textContent = "Онлайн-пошук по Україні доступний";
      locOnlineBadge.className = "badge badge-success";
      locSearchInput.disabled = onlineSearchInFlight;
      locSearchBtn.disabled = onlineSearchInFlight;
      if (locSearchHint) {
        locSearchHint.textContent = "Введіть назву міста, селища чи села (від 2 символів) і натисніть «Пошук» або Enter.";
      }
    } else if (checking) {
      locOnlineBadge.textContent = "Перевірка доступу до Інтернету…";
      locOnlineBadge.className = "badge badge-warn";
      locSearchInput.disabled = true;
      locSearchBtn.disabled = true;
      if (locSearchHint) {
        locSearchHint.textContent = "Перевіряємо підключення пристрою до Інтернету… Офлайн-список і ручний ввід доступні нижче.";
      }
    } else {
      locOnlineBadge.textContent = "Офлайн-режим: вбудований список і ручний ввід";
      locOnlineBadge.className = "badge badge-neutral";
      locSearchInput.disabled = true;
      locSearchBtn.disabled = true;
      if (locSearchHint) {
        locSearchHint.textContent = "Розширений онлайн-пошук недоступний без Інтернету на платі ESP32. Скористайтеся списком або ручним вводом нижче.";
      }
    }
  }

  function clearOnlineSearchResults() {
    if (!locSearchResults) {
      return;
    }
    locSearchResults.innerHTML = "";
    locSearchResults.classList.add("hidden");
  }

  function formatAdminContext(item) {
    const parts = [];
    if (item.admin1) {
      parts.push(item.admin1);
    }
    if (item.admin2 && item.admin2 !== item.admin1) {
      parts.push(item.admin2);
    }
    if (Number.isFinite(Number(item.latitude)) && Number.isFinite(Number(item.longitude))) {
      parts.push(Number(item.latitude).toFixed(4) + ", " + Number(item.longitude).toFixed(4));
    }
    return parts.join(" • ");
  }

  async function runOnlineLocationSearch() {
    if (!locSearchInput || !locSearchBtn || onlineSearchInFlight) {
      return;
    }

    hideAlert(locSearchFeedback);
    clearOnlineSearchResults();

    if (!onlineSearchAvailable) {
      showAlert(locSearchFeedback, "Онлайн-пошук недоступний без підключення пристрою до Інтернету. Скористайтеся офлайн-списком або ручним вводом.", true);
      return;
    }

    const q = locSearchInput.value.trim();
    const charCount = Array.from(q).length;
    if (charCount < 2) {
      showAlert(locSearchFeedback, "Введіть щонайменше 2 символи для пошуку населеного пункту України.", true);
      return;
    }
    if (getUtf8ByteLength(q) > 64) {
      showAlert(locSearchFeedback, "Пошуковий запит занадто довгий (максимум 64 байти UTF-8).", true);
      return;
    }

    onlineSearchInFlight = true;
    locSearchInput.disabled = true;
    locSearchBtn.disabled = true;
    locSearchBtn.textContent = "Пошук…";

    try {
      const res = await fetch("/api/location/search?q=" + encodeURIComponent(q), { cache: "no-store" });
      const payload = await res.json();

      if (!res.ok) {
        showAlert(locSearchFeedback, payload.message || "Не вдалося виконати онлайн-пошук. Скористайтеся офлайн-списком або ручним вводом.", true);
        if (payload.error === "OFFLINE") {
          updateInternetUi({ available: false, checked: true, checking: false });
        }
        return;
      }

      const results = Array.isArray(payload.results) ? payload.results : [];
      if (results.length === 0) {
        showAlert(locSearchFeedback, "Населених пунктів України за запитом «" + q + "» не знайдено.", true);
        return;
      }

      locSearchResults.innerHTML = "";
      results.forEach(function (item) {
        const li = document.createElement("li");
        li.className = "search-result-item";
        li.setAttribute("role", "option");

        const nameEl = document.createElement("span");
        nameEl.className = "search-result-name";
        nameEl.textContent = item.name;

        const metaEl = document.createElement("span");
        metaEl.className = "search-result-meta";
        metaEl.textContent = formatAdminContext(item);

        li.appendChild(nameEl);
        li.appendChild(metaEl);

        li.addEventListener("click", function () {
          locFormDirty = true;
          inputLocName.value = item.name;
          inputLocLat.value = Number(item.latitude).toFixed(4);
          inputLocLon.value = Number(item.longitude).toFixed(4);
          const matchIdx = findSettlementIndex(item.name, Number(item.latitude), Number(item.longitude));
          selectUaCity.value = matchIdx >= 0 ? String(matchIdx) : MANUAL_CITY_VALUE;
          clearOnlineSearchResults();
          hideAlert(locFeedback);
          showAlert(locSearchFeedback, "Підставлено: " + item.name + (item.admin1 ? " (" + item.admin1 + ")" : "") + ". Натисніть «Зберегти місце знаходження».", false);
        });

        locSearchResults.appendChild(li);
      });

      locSearchResults.classList.remove("hidden");
    } catch (err) {
      showAlert(locSearchFeedback, "Помилка з'єднання під час онлайн-пошуку. Перевірте мережу або скористайтеся офлайн-списком.", true);
    } finally {
      onlineSearchInFlight = false;
      locSearchBtn.textContent = "Пошук";
      locSearchInput.disabled = !onlineSearchAvailable;
      locSearchBtn.disabled = !onlineSearchAvailable;
    }
  }

  async function fetchStatus() {
    if (onlineSearchInFlight) {
      return;
    }
    try {
      const res = await fetch("/api/status", { cache: "no-store" });
      if (!res.ok) {
        throw new Error("HTTP " + res.status);
      }
      const data = await res.json();

      updateFsmBadge(data.fsm_state, data.sta && data.sta.connected);

      if (data.sta) {
        staConnectedEl.textContent = data.sta.connected ? "Підключено" : "Відключено";
        staSsidEl.textContent = data.sta.ssid || "Не налаштовано";
        staIpEl.textContent = data.sta.ip || "0.0.0.0";
        staRssiEl.textContent = data.sta.connected ? data.sta.rssi + " dBm" : "—";

        if (data.sta.last_error) {
          showAlert(errorBanner, data.sta.last_error, true);
        } else {
          hideAlert(errorBanner);
        }

        if (!inputStaSsid.value && data.sta.ssid) {
          inputStaSsid.value = data.sta.ssid;
        }
      }

      if (data.ap) {
        apSsidEl.textContent = data.ap.ssid || "ESP Weather Clock";
        apIpEl.textContent = data.ap.ip || "192.168.4.1";
        apClientsEl.textContent = String(data.ap.client_count ?? 0);
        apChannelEl.textContent = String(data.ap.channel ?? 1);
      }

      if (data.location) {
        syncLocationFormFromStatus(data.location);
      }

      if (data.internet) {
        updateInternetUi(data.internet);
      } else {
        updateInternetUi({ available: false, checked: false, checking: false });
      }

      if (data.system) {
        sysUptimeEl.textContent = formatUptime(data.system.uptime_sec);
        sysHeapEl.textContent = formatBytes(data.system.free_heap_bytes);
        sysMinHeapEl.textContent = formatBytes(data.system.min_free_heap_bytes);
        if (data.system.mdns_host) {
          mdnsLinkEl.textContent = data.system.mdns_host;
          mdnsLinkEl.href = "http://" + data.system.mdns_host + "/";
        }
      }

      updateSensorUi(data.sensor);
      updateDisplayUi(data.display);
      updateDebugClockFromStatus(data.clock);
      updateDebugWeatherSummary(data.weather_summary);
    } catch (err) {
      fsmBadge.textContent = "Очікування зв'язку…";
      fsmBadge.className = "badge badge-warn";
    }
  }

  async function scanNetworks() {
    btnScan.disabled = true;
    btnScan.textContent = "Сканування…";
    scanContainer.classList.remove("hidden");
    scanList.innerHTML = "";

    const loadingItem = document.createElement("li");
    loadingItem.className = "scan-item";
    loadingItem.textContent = "Пошук доступних мереж 2.4 ГГц…";
    scanList.appendChild(loadingItem);

    try {
      const res = await fetch("/api/wifi/scan", { cache: "no-store" });
      const data = await res.json();
      scanList.innerHTML = "";

      const networks = Array.isArray(data.networks) ? data.networks : [];
      if (networks.length === 0) {
        const emptyItem = document.createElement("li");
        emptyItem.className = "scan-item";
        emptyItem.textContent = "Мереж не знайдено. Введіть SSID вручну.";
        scanList.appendChild(emptyItem);
      } else {
        networks.forEach(function (net) {
          const li = document.createElement("li");
          li.className = "scan-item";
          li.setAttribute("role", "option");

          const nameSpan = document.createElement("span");
          nameSpan.textContent = (net.secure ? "🔒 " : "🔓 ") + net.ssid;

          const metaSpan = document.createElement("span");
          metaSpan.textContent = net.rssi + " dBm (Ch " + net.channel + ")";

          li.appendChild(nameSpan);
          li.appendChild(metaSpan);

          li.addEventListener("click", function () {
            inputStaSsid.value = net.ssid;
            inputStaPass.focus();
          });

          scanList.appendChild(li);
        });
      }
    } catch (err) {
      scanList.innerHTML = "";
      const errItem = document.createElement("li");
      errItem.className = "scan-item";
      errItem.textContent = "Не вдалося виконати сканування мереж.";
      scanList.appendChild(errItem);
    } finally {
      btnScan.disabled = false;
      btnScan.textContent = "Сканувати мережі";
    }
  }

  if (selectUaCity) {
    selectUaCity.addEventListener("change", function () {
      locFormDirty = true;
      hideAlert(locFeedback);
      const val = selectUaCity.value;
      if (val === "" || val === MANUAL_CITY_VALUE) {
        if (val === MANUAL_CITY_VALUE) {
          inputLocName.focus();
        }
        return;
      }
      const idx = Number(val);
      const city = UA_SETTLEMENTS[idx];
      if (city) {
        inputLocName.value = city.name;
        inputLocLat.value = city.lat.toFixed(4);
        inputLocLon.value = city.lon.toFixed(4);
      }
    });
  }

  function onManualLocationInput() {
    locFormDirty = true;
    const name = inputLocName.value.trim();
    const lat = Number(inputLocLat.value.trim().replace(",", "."));
    const lon = Number(inputLocLon.value.trim().replace(",", "."));
    if (name && Number.isFinite(lat) && Number.isFinite(lon)) {
      const idx = findSettlementIndex(name, lat, lon);
      selectUaCity.value = idx >= 0 ? String(idx) : MANUAL_CITY_VALUE;
    } else {
      selectUaCity.value = MANUAL_CITY_VALUE;
    }
  }

  if (inputLocName && inputLocLat && inputLocLon) {
    inputLocName.addEventListener("input", onManualLocationInput);
    inputLocLat.addEventListener("input", onManualLocationInput);
    inputLocLon.addEventListener("input", onManualLocationInput);
  }

  if (formLocation) {
    formLocation.addEventListener("submit", async function (e) {
      e.preventDefault();
      hideAlert(locFeedback);

      const name = inputLocName.value.trim();
      const latRaw = inputLocLat.value.trim().replace(",", ".");
      const lonRaw = inputLocLon.value.trim().replace(",", ".");

      const nameBytes = getUtf8ByteLength(name);
      if (name.length === 0 || nameBytes < 1 || nameBytes > 64) {
        showAlert(locFeedback, "Вкажіть назву населеного пункту (до 64 байтів UTF-8).", true);
        return;
      }

      if (latRaw === "" || lonRaw === "") {
        showAlert(locFeedback, "Вкажіть числові значення широти (-90..90) та довготи (-180..180).", true);
        return;
      }

      const latitude = Number(latRaw);
      const longitude = Number(lonRaw);

      if (!Number.isFinite(latitude) || latitude < -90 || latitude > 90) {
        showAlert(locFeedback, "Широта (Latitude) має бути числом у межах від -90 до 90.", true);
        return;
      }

      if (!Number.isFinite(longitude) || longitude < -180 || longitude > 180) {
        showAlert(locFeedback, "Довгота (Longitude) має бути числом у межах від -180 до 180.", true);
        return;
      }

      inputLocLat.value = String(latitude);
      inputLocLon.value = String(longitude);
      btnLocSubmit.disabled = true;

      try {
        const res = await fetch("/api/location", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({
            name: name,
            latitude: latitude,
            longitude: longitude
          })
        });
        const payload = await res.json();
        if (!res.ok) {
          showAlert(locFeedback, payload.message || "Помилка збереження місця знаходження.", true);
        } else {
          locFormDirty = false;
          if (payload.location) {
            syncLocationFormFromStatus(payload.location);
          } else {
            updateLocationBadge(true, name);
          }
          showAlert(locFeedback, payload.message || "Місце знаходження успішно збережено.", false);
        }
      } catch (err) {
        showAlert(locFeedback, "Не вдалося з'єднатися з пристроєм для збереження локації.", true);
      } finally {
        btnLocSubmit.disabled = false;
      }
    });
  }

  formSta.addEventListener("submit", async function (e) {
    e.preventDefault();
    hideAlert(staFeedback);

    const ssid = inputStaSsid.value.trim();
    const password = inputStaPass.value;

    if (ssid.length < 1 || ssid.length > 32) {
      showAlert(staFeedback, "SSID має містити від 1 до 32 символів.", true);
      return;
    }
    if (password.length > 0 && (password.length < 8 || password.length > 63)) {
      showAlert(staFeedback, "Пароль Wi-Fi має містити від 8 до 63 символів або бути порожнім для відкритої мережі.", true);
      return;
    }

    btnStaSubmit.disabled = true;
    try {
      const res = await fetch("/api/wifi/connect", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ ssid: ssid, password: password })
      });
      const payload = await res.json();
      if (!res.ok) {
        showAlert(staFeedback, payload.message || "Помилка збереження налаштувань.", true);
      } else {
        showAlert(staFeedback, payload.message || "Налаштування збережено. Виконується підключення…", false);
        setTimeout(fetchStatus, 1500);
      }
    } catch (err) {
      showAlert(staFeedback, "Запит відправлено. Якщо радіоканал змінився, перепідключіться до точки доступу.", false);
    } finally {
      btnStaSubmit.disabled = false;
    }
  });

  formAp.addEventListener("submit", async function (e) {
    e.preventDefault();
    hideAlert(apFeedback);

    const password = inputApPass.value;
    if (password.length < 8 || password.length > 63) {
      showAlert(apFeedback, "Пароль точки доступу має містити від 8 до 63 символів.", true);
      return;
    }

    btnApSubmit.disabled = true;
    try {
      const res = await fetch("/api/wifi/ap-password", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ password: password })
      });
      const payload = await res.json();
      if (!res.ok) {
        showAlert(apFeedback, payload.message || "Помилка оновлення пароля AP.", true);
      } else {
        showAlert(apFeedback, payload.message || "Пароль точки доступу успішно оновлено.", false);
        inputApPass.value = "";
      }
    } catch (err) {
      showAlert(apFeedback, "Пароль оновлено. Перепідключіться до 'ESP Weather Clock' з новим паролем.", false);
    } finally {
      btnApSubmit.disabled = false;
    }
  });

  btnFactoryReset.addEventListener("click", async function () {
    if (!window.confirm("Скинути всі налаштування Wi-Fi та місця знаходження до заводських (пароль точки доступу: weather1)?")) {
      return;
    }
    hideAlert(apFeedback);
    hideAlert(locFeedback);
    btnFactoryReset.disabled = true;
    try {
      const res = await fetch("/api/wifi/reset", { method: "POST" });
      const payload = await res.json();
      showAlert(apFeedback, payload.message || "Налаштування скинуто до заводських.", false);
      inputStaSsid.value = "";
      inputStaPass.value = "";
      locFormDirty = false;
      syncLocationFormFromStatus({ configured: false, name: "", latitude: 0, longitude: 0 });
      setTimeout(fetchStatus, 1500);
    } catch (err) {
      showAlert(apFeedback, "Налаштування скинуто. Перепідключіться з паролем weather1.", false);
    } finally {
      btnFactoryReset.disabled = false;
    }
  });

  document.querySelectorAll(".btn-toggle-pass").forEach(function (btn) {
    btn.addEventListener("click", function () {
      const targetId = btn.getAttribute("data-target");
      const input = document.getElementById(targetId);
      if (input) {
        input.type = input.type === "password" ? "text" : "password";
      }
    });
  });

  initSettlementDropdown();
  btnRefresh.addEventListener("click", fetchStatus);
  btnScan.addEventListener("click", scanNetworks);

  if (locSearchBtn) {
    locSearchBtn.addEventListener("click", runOnlineLocationSearch);
  }
  if (locSearchInput) {
    locSearchInput.addEventListener("keydown", function (e) {
      if (e.key === "Enter") {
        e.preventDefault();
        runOnlineLocationSearch();
      }
    });
  }

  /* --- Debug Weather & Time Panel (004-weather-time-sync) --- */
  const dbgWeatherBadge = document.getElementById("dbg-weather-badge");
  const dbgClockTime = document.getElementById("dbg-clock-time");
  const dbgClockDate = document.getElementById("dbg-clock-date");
  const dbgClockSyncBadge = document.getElementById("dbg-clock-sync-badge");
  const dbgClockTz = document.getElementById("dbg-clock-tz");
  const dbgClockSource = document.getElementById("dbg-clock-source");
  const dbgValidUntil = document.getElementById("dbg-weather-valid-until");
  const dbgWeatherErr = document.getElementById("dbg-weather-error");
  const dbgCurrentCard = document.getElementById("dbg-current-hour");
  const dbgCurTitle = document.getElementById("dbg-cur-title");
  const dbgCurDesc = document.getElementById("dbg-cur-desc");
  const dbgCurTemp = document.getElementById("dbg-cur-temp");
  const dbgCurApp = document.getElementById("dbg-cur-app");
  const dbgCurHum = document.getElementById("dbg-cur-hum");
  const dbgCurPop = document.getElementById("dbg-cur-pop");
  const dbgCurPrecip = document.getElementById("dbg-cur-precip");
  const dbgCurPres = document.getElementById("dbg-cur-pres");
  const dbgCurWind = document.getElementById("dbg-cur-wind");
  const dbgCurDay = document.getElementById("dbg-cur-day");
  const dbgHourlyTbody = document.getElementById("dbg-hourly-tbody");
  const btnDbgReload = document.getElementById("btn-dbg-reload");
  const btnDbgSync = document.getElementById("btn-dbg-sync");
  const dbgSyncFeedback = document.getElementById("dbg-sync-feedback");
  const dbgDayTabs = document.querySelectorAll(".dbg-day-tab");

  let liveClockState = { synced: false, baseUtc: 0, offsetSec: 7200, basePerfMs: 0 };
  let dbgForecastData = null;
  let dbgSelectedDay = 0;
  let lastFetchedForecastUtc = 0;

  function pad2(n) {
    return n < 10 ? "0" + n : String(n);
  }

  function renderLiveClockTick() {
    if (!dbgClockTime || !dbgClockDate) return;
    if (!liveClockState.synced) {
      dbgClockTime.textContent = "--:--:--";
      dbgClockDate.textContent = "Час не синхронізовано";
      return;
    }
    const elapsedSec = Math.floor((Date.now() - liveClockState.basePerfMs) / 1000);
    const localMs = (liveClockState.baseUtc + elapsedSec + liveClockState.offsetSec) * 1000;
    const d = new Date(localMs);
    dbgClockTime.textContent =
      pad2(d.getUTCHours()) + ":" + pad2(d.getUTCMinutes()) + ":" + pad2(d.getUTCSeconds());
    dbgClockDate.textContent =
      d.getUTCFullYear() + "-" + pad2(d.getUTCMonth() + 1) + "-" + pad2(d.getUTCDate());
  }

  function updateDebugClockFromStatus(clock) {
    if (!clock || !dbgClockSyncBadge) return;
    if (clock.synced && clock.utc_epoch > 0) {
      liveClockState.synced = true;
      liveClockState.baseUtc = clock.utc_epoch;
      liveClockState.offsetSec = clock.utc_offset_sec || 0;
      liveClockState.basePerfMs = Date.now();
      dbgClockSyncBadge.textContent = "Синхронізовано";
      dbgClockSyncBadge.className = "badge badge-success";
    } else {
      liveClockState.synced = false;
      dbgClockSyncBadge.textContent = "Не синхронізовано";
      dbgClockSyncBadge.className = "badge badge-warn";
    }
    if (dbgClockTz) {
      const offH = Math.trunc((clock.utc_offset_sec || 0) / 3600);
      const sign = offH >= 0 ? "+" : "";
      dbgClockTz.textContent =
        "Пояс: " + (clock.timezone || "Europe/Kyiv") + " (" + (clock.tz_abbr || "EET") +
        ", UTC" + sign + offH + (clock.tz_from_location ? ", локація" : ", за замовч.") + ")";
    }
    if (dbgClockSource) {
      dbgClockSource.textContent = "Джерело часу: " + (clock.source || "none");
    }
    renderLiveClockTick();
  }

  function validityBadgeInfo(validity) {
    switch (validity) {
      case "valid":             return { text: "Актуальний", cls: "badge badge-success" };
      case "expired":           return { text: "Застарілий", cls: "badge badge-error" };
      case "location_mismatch": return { text: "Локацію змінено", cls: "badge badge-warn" };
      case "no_location":       return { text: "Локацію не задано", cls: "badge badge-warn" };
      default:                  return { text: "Відсутній", cls: "badge badge-neutral" };
    }
  }

  function updateDebugWeatherSummary(summary) {
    if (!summary || !dbgWeatherBadge) return;
    const info = validityBadgeInfo(summary.validity);
    dbgWeatherBadge.textContent = summary.sync_in_progress ? "Синхронізація…" : info.text;
    dbgWeatherBadge.className = info.cls;

    if (dbgValidUntil) {
      dbgValidUntil.textContent = summary.valid_until_local
        ? "Дійсний до: " + summary.valid_until_local.replace("T", " ") + " (" + (summary.location_name || "—") + ")"
        : "Дійсний до: —";
    }

    if (dbgWeatherErr) {
      if (summary.last_error) {
        dbgWeatherErr.textContent = "Остання помилка синхронізації: " + summary.last_error;
        dbgWeatherErr.classList.remove("hidden");
      } else {
        dbgWeatherErr.classList.add("hidden");
      }
    }

    if (dbgCurrentCard && summary.current_hour) {
      const c = summary.current_hour;
      dbgCurrentCard.classList.remove("hidden");
      dbgCurTitle.textContent = "Поточна година (" + (c.local_iso || "").replace("T", " ") + ")";
      dbgCurDesc.textContent = (c.weather_desc || "—") + " (WMO " + c.weather_code + ")";
      dbgCurTemp.textContent = c.temp_c.toFixed(1) + " °C";
      dbgCurApp.textContent = c.apparent_temp_c.toFixed(1) + " °C";
      dbgCurHum.textContent = c.humidity_pct + " %";
      dbgCurPop.textContent = c.precip_prob_pct + " %";
      dbgCurPrecip.textContent = c.precip_mm.toFixed(1) + " мм";
      dbgCurPres.textContent = c.pressure_hpa.toFixed(1) + " гПа";
      dbgCurWind.textContent = c.wind_speed_kmh.toFixed(1) + " км/год (" + c.wind_dir_deg + "°)";
      dbgCurDay.textContent = c.is_day ? "День ☀" : "Ніч ☾";
    } else if (dbgCurrentCard) {
      dbgCurrentCard.classList.add("hidden");
    }

    if (summary.has_data && summary.fetched_utc && summary.fetched_utc !== lastFetchedForecastUtc) {
      lastFetchedForecastUtc = summary.fetched_utc;
      fetchDebugWeather();
    }
  }

  function renderDebugHourlyTable() {
    if (!dbgHourlyTbody) return;
    dbgHourlyTbody.innerHTML = "";
    const fc = dbgForecastData && dbgForecastData.forecast;
    if (!fc || !fc.has_data || !Array.isArray(fc.hourly) || fc.hourly.length === 0) {
      const tr = document.createElement("tr");
      const td = document.createElement("td");
      td.colSpan = 10;
      td.className = "debug-empty-cell";
      td.textContent = "Немає завантажених погодинних даних.";
      tr.appendChild(td);
      dbgHourlyTbody.appendChild(tr);
      return;
    }

    const startIdx = dbgSelectedDay * 24;
    const endIdx = Math.min(startIdx + 24, fc.hourly.length);
    for (let i = startIdx; i < endIdx; i++) {
      const p = fc.hourly[i];
      const tr = document.createElement("tr");
      if (i === fc.current_hour_index) {
        tr.className = "is-current-hour";
      }
      const cells = [
        (p.local || "").replace("T", " "),
        p.temp.toFixed(1),
        p.app.toFixed(1),
        String(p.code),
        p.hum + "%",
        p.pp + "%",
        p.pr.toFixed(1),
        p.pres.toFixed(1),
        p.ws.toFixed(1) + "@" + p.wd + "°",
        p.day ? "☀" : "☾"
      ];
      cells.forEach(function (val) {
        const td = document.createElement("td");
        td.textContent = val;
        tr.appendChild(td);
      });
      dbgHourlyTbody.appendChild(tr);
    }
  }

  async function fetchDebugWeather() {
    try {
      const res = await fetch("/api/debug/weather", { cache: "no-store" });
      if (!res.ok) return;
      dbgForecastData = await res.json();
      if (dbgForecastData.clock) {
        updateDebugClockFromStatus(dbgForecastData.clock);
      }
      renderDebugHourlyTable();
    } catch (err) {
      /* Ignore transient errors during reconnect */
    }
  }

  async function triggerDebugSync() {
    if (!btnDbgSync) return;
    btnDbgSync.disabled = true;
    hideAlert(dbgSyncFeedback);
    try {
      const res = await fetch("/api/debug/weather/sync", { method: "POST" });
      const data = await res.json();
      showAlert(
        dbgSyncFeedback,
        data.internet_available
          ? "Запущено позачергову синхронізацію та вивід у Serial-монітор."
          : "Інтернет відсутній: поточний офлайн-стан і кеш виведено у Serial-монітор.",
        false
      );
      setTimeout(function () {
        fetchStatus();
        fetchDebugWeather();
      }, 2000);
    } catch (err) {
      showAlert(dbgSyncFeedback, "Не вдалося надіслати запит синхронізації.", true);
    } finally {
      btnDbgSync.disabled = false;
    }
  }

  dbgDayTabs.forEach(function (tab) {
    tab.addEventListener("click", function () {
      dbgSelectedDay = Number(tab.getAttribute("data-day")) || 0;
      dbgDayTabs.forEach(function (t) { t.classList.remove("active"); });
      tab.classList.add("active");
      renderDebugHourlyTable();
    });
  });

  if (btnDbgReload) {
    btnDbgReload.addEventListener("click", fetchDebugWeather);
  }
  if (btnDbgSync) {
    btnDbgSync.addEventListener("click", triggerDebugSync);
  }

  if (btnDispRefresh) {
    btnDispRefresh.addEventListener("click", function () {
      sendDisplayAction({ action: "refresh" });
    });
  }
  if (btnDispSleepToggle) {
    btnDispSleepToggle.addEventListener("click", function () {
      sendDisplayAction({ action: dispIsSleeping ? "wake" : "sleep" });
    });
  }
  if (btnDispReinit) {
    btnDispReinit.addEventListener("click", function () {
      sendDisplayAction({ action: "reinit" });
    });
  }
  if (btnDispExitTest) {
    btnDispExitTest.addEventListener("click", function () {
      sendDisplayAction({ action: "exit_test" });
    });
  }
  btnDispScreens.forEach(function (btn) {
    btn.addEventListener("click", function () {
      const scr = btn.getAttribute("data-screen");
      if (scr) {
        sendDisplayAction({ action: "screen", screen: scr });
      }
    });
  });
  btnDispTests.forEach(function (btn) {
    btn.addEventListener("click", function () {
      const pat = btn.getAttribute("data-pattern");
      if (pat) {
        sendDisplayAction({ action: "test", pattern: pat });
      }
    });
  });

  fetchStatus();
  fetchDebugWeather();
  setInterval(renderLiveClockTick, 1000);
  setInterval(fetchStatus, 4000);
})();
