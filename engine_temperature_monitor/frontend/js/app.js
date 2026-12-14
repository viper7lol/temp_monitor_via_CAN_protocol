"use strict";

(() => {
  const $ = (id) => document.getElementById(id);

  const state = {
    settings: {
      warning_threshold: 30,
      offline_timeout_s: 12,
    },
    latestTemp: null,
    sessionMin: null,
    sessionMax: null,
    sampleCount: 0,
    activeView: "overview",
  };

  const VIEW_TITLES = {
    overview: "Tổng quan hệ thống",
    devices: "Quản lý thiết bị, CAN & nhật ký",
    settings: "Cài đặt hệ thống",
  };

  function normalizeStatus(rawStatus) {
    return rawStatus === "NORMAL" ? "NORMAL" : "WARNING";
  }

  function statusLabel(rawStatus) {
    return normalizeStatus(rawStatus) === "NORMAL" ? "BÌNH THƯỜNG" : "CẢNH BÁO";
  }

  function statusClass(rawStatus) {
    const s = String(rawStatus || "unknown").toLowerCase();
    if (s === "normal" || s === "connected" || s === "online") return `status-${s}`;
    if (s === "offline" || s === "unknown") return `status-${s}`;
    return "status-warning";
  }

  function formatDateTime(isoStr) {
    if (!isoStr) return "--";
    const d = new Date(isoStr);
    if (Number.isNaN(d.getTime())) return isoStr;
    return d.toLocaleString("vi-VN", { hour12: false });
  }

  function formatTime(isoStr) {
    if (!isoStr) return "--:--:--";
    const d = new Date(isoStr);
    if (Number.isNaN(d.getTime())) return isoStr;
    return d.toLocaleTimeString("vi-VN", { hour12: false });
  }

  function escapeHtml(text) {
    const div = document.createElement("div");
    div.textContent = text == null ? "" : String(text);
    return div.innerHTML;
  }

  function pickDisplayTemp(r) {
    const raw = Number(r.temperature);
    if (!Number.isFinite(raw)) return 0;
    if (Math.round((raw % 1) * 100) !== 0 || r.temp_avg == null) return raw;
    const avg = Number(r.temp_avg);
    if (!Number.isFinite(avg)) return raw;
    return Math.abs(raw - avg) < 1.0 ? avg : Number((0.75 * raw + 0.25 * avg).toFixed(1));
  }

  // ── Cảnh báo (≥ ngưỡng 30°C): popup + chuông ──
  const alarm = {
    active: false,
    dismissed: false,
    soundOn: true,
    audioCtx: null,
    timer: null,
  };
  const ALARM_MAX_AGE_MS = 20000;

  function getAudioContext() {
    if (!alarm.audioCtx) {
      const AC = window.AudioContext || window.webkitAudioContext;
      if (!AC) return null;
      alarm.audioCtx = new AC();
    }
    if (alarm.audioCtx.state === "suspended") {
      alarm.audioCtx
        .resume()
        .then(() => {
          if (alarm.active && alarm.soundOn) ringOnce();
        })
        .catch(() => {});
    }
    return alarm.audioCtx;
  }

  function playBellSound() {
    const ctx = getAudioContext();
    if (!ctx || ctx.state !== "running") return false;
    const now = ctx.currentTime;
    [0, 0.4].forEach((offset) => {
      [880, 1320, 1760].forEach((freq, i) => {
        const osc = ctx.createOscillator();
        const gain = ctx.createGain();
        const t0 = now + offset;
        osc.type = "sine";
        osc.frequency.value = freq;
        gain.gain.setValueAtTime(0.0001, t0);
        gain.gain.exponentialRampToValueAtTime(0.3 / (i + 1), t0 + 0.02);
        gain.gain.exponentialRampToValueAtTime(0.0001, t0 + 0.9);
        osc.connect(gain);
        gain.connect(ctx.destination);
        osc.start(t0);
        osc.stop(t0 + 0.95);
      });
    });
    return true;
  }

  function ringOnce() {
    let hint = "";
    if (!alarm.soundOn) {
      hint = "Chuông đang tắt – bấm biểu tượng 🔔 trên thanh trên cùng để bật.";
    } else if (!playBellSound()) {
      hint = "Trình duyệt đang chặn âm thanh – hãy bấm vào trang hoặc biểu tượng 🔔 để bật chuông.";
    }
    $("alarmHint").textContent = hint;
  }

  function startAlarm(temp, dhtFault, dhtText) {
    const limit = state.settings.warning_threshold;
    $("alarmTitle").textContent = "CẢNH BÁO NHIỆT ĐỘ!";
    $("alarmMsg").textContent = dhtFault
      ? `Cảnh báo lỗi cảm biến DHT11 (${dhtText})`
      : `Nhiệt độ động cơ ${temp.toFixed(1)}°C đã vượt ngưỡng cảnh báo ${limit}°C`;
    if (alarm.active) return;
    alarm.active = true;
    $("alarmPopup").style.display = "flex";
    $("bellBtn").classList.add("ringing");
    ringOnce();
    alarm.timer = setInterval(ringOnce, 2500);
  }

  function stopAlarm() {
    clearInterval(alarm.timer);
    alarm.timer = null;
    alarm.active = false;
    $("alarmPopup").style.display = "none";
    $("bellBtn").classList.remove("ringing");
  }

  function evaluateAlarm(r, temp, normStatus, isLive = false) {
    const isAlert = normStatus === "WARNING" || temp >= Number(state.settings.warning_threshold);
    if (!isAlert) {
      alarm.dismissed = false;
      stopAlarm();
      return;
    }
    if (!isLive) {
      const age = Date.now() - new Date(r.timestamp || r.created_at).getTime();
      const fresh = Number.isNaN(age) || age < ALARM_MAX_AGE_MS;
      if (!fresh) return;
    }
    if (alarm.dismissed) return;
    const dhtFault = Number(r.dht_status || 0) !== 0;
    startAlarm(temp, dhtFault, r.dht_status_text || r.dht_status);
  }

  function switchView(view) {
    state.activeView = view;
    document.querySelectorAll(".nav-item").forEach((btn) => {
      btn.classList.toggle("active", btn.dataset.view === view);
    });
    document.querySelectorAll(".view").forEach((sec) => {
      sec.classList.toggle("active", sec.id === `view-${view}`);
    });
    $("pageTitle").textContent = VIEW_TITLES[view] || "Dashboard";
    $("sidebar").classList.remove("open");

    if (view === "devices") loadDevicesAndEvents();
  }

  function updateClock() {
    $("liveClock").textContent = new Date().toLocaleTimeString("vi-VN", { hour12: false });
  }

  function applySettingsUI(settings) {
    if (!settings) return;
    state.settings = { ...state.settings, ...settings };
    $("setWarn").value = state.settings.warning_threshold;
    $("setTimeout").value = state.settings.offline_timeout_s;

    $("gaugeLegend").innerHTML = `
      <span class="leg ok">Bình thường &lt;${state.settings.warning_threshold}°C</span>
      <span class="leg emerg">Cảnh báo ≥${state.settings.warning_threshold}°C</span>
    `;

    DashboardCharts.drawGauge($("gaugeCanvas"), state.latestTemp, state.settings);
    DashboardCharts.syncThresholdLine(state.settings);
  }

  function renderReading(r, isLive = false) {
    if (!r) return;
    const temp = pickDisplayTemp(r);
    state.latestTemp = temp;

    if (state.sessionMin === null || temp < state.sessionMin) state.sessionMin = temp;
    if (state.sessionMax === null || temp > state.sessionMax) state.sessionMax = temp;

    $("kpiTemp").textContent = temp.toFixed(1);
    const avgTxt = r.temp_avg != null ? Number(r.temp_avg).toFixed(1) : temp.toFixed(1);
    const humTxt = r.humidity != null ? `${Number(r.humidity).toFixed(0)} %` : "-- %";
    $("kpiTempAvg").textContent = `Trung bình lọc: ${avgTxt} °C · Độ ẩm: ${humTxt}`;

    const dhtOk = Number(r.dht_status || 0) === 0;
    const normStatus =
      !dhtOk || temp >= Number(state.settings.warning_threshold)
        ? "WARNING"
        : normalizeStatus(r.engine_status || "NORMAL");

    const pill = $("kpiEngineStatus");
    pill.textContent = statusLabel(normStatus);
    pill.className = `status-pill ${statusClass(normStatus)}`;

    $("kpiSensorState").textContent = dhtOk
      ? `DHT11: OK · S32K Warn: ${r.s32k_warning ? "ON" : "OFF"}`
      : `DHT11 Lỗi (${r.dht_status_text || r.dht_status})`;

    if (r.can_status) {
      const canEl = $("kpiCanStatus");
      canEl.textContent = r.can_status;
      canEl.className = `status-pill ${statusClass(r.can_status)}`;
    }
    if (r.lost_frames != null || r.rx_err_count != null) {
      $("kpiCanMeta").textContent = `Mất khung: ${r.lost_frames ?? 0} · Lỗi RX: ${r.rx_err_count ?? 0}`;
    }

    $("kpiLastUpdate").textContent = formatTime(r.timestamp || r.created_at);
    $("kpiSessionMinMax").textContent =
      `Phiên: Min ${state.sessionMin.toFixed(1)}°C / Max ${state.sessionMax.toFixed(1)}°C`;

    $("overviewNodeTag").textContent = r.device_id || "S32K144_NODE_01";
    $("gaugeVal").textContent = temp.toFixed(1);
    $("gaugeHumVal").textContent = `Độ ẩm: ${humTxt}RH`;
    DashboardCharts.drawGauge($("gaugeCanvas"), temp, state.settings);

    if (normStatus === "WARNING") {
      $("alertBannerMsg").textContent = !dhtOk
        ? `CẢNH BÁO: Lỗi cảm biến DHT11 trên ${r.device_id}!`
        : `CẢNH BÁO: Nhiệt độ ${temp.toFixed(1)}°C vượt ngưỡng ${state.settings.warning_threshold}°C tại ${r.device_id}`;
      $("alertBanner").style.display = "flex";
    } else {
      $("alertBanner").style.display = "none";
    }

    evaluateAlarm(r, temp, normStatus, isLive);
  }

  function renderDeviceSummary(dev) {
    if (!dev) return;
    const espEl = $("kpiEspStatus");
    espEl.textContent = dev.wifi_status || "OFFLINE";
    espEl.className = `status-pill ${statusClass(dev.wifi_status)}`;
    $("kpiEspMeta").textContent = `RSSI: ${dev.rssi ?? "--"} dBm · FW: ${dev.firmware_version || "-"}`;

    const canEl = $("kpiCanStatus");
    canEl.textContent = dev.can_status || "UNKNOWN";
    canEl.className = `status-pill ${statusClass(dev.can_status)}`;
    $("kpiCanMeta").textContent = `Mất khung: ${dev.lost_frames ?? 0} · Lỗi RX: ${dev.rx_err_count ?? 0}`;
  }

  function renderActiveAlertsSummary(alerts) {
    $("kpiAlertCount").textContent = alerts.length;
    $("kpiAlertLatest").textContent = alerts.length
      ? `CẢNH BÁO: ${alerts[0].message}`
      : "Không có cảnh báo đang mở";
  }

  function renderOverviewAlerts(alerts) {
    const tbody = $("overviewAlertBody");
    if (!alerts.length) {
      tbody.innerHTML = '<tr><td colspan="7" class="empty">Chưa có cảnh báo</td></tr>';
      return;
    }
    tbody.innerHTML = alerts
      .slice(0, 8)
      .map(
        (a) => `
      <tr>
        <td>${escapeHtml(formatDateTime(a.created_at))}</td>
        <td>${escapeHtml(a.device_id)}</td>
        <td><span class="status-pill status-warning">CẢNH BÁO</span></td>
        <td>${Number(a.temperature).toFixed(1)} °C</td>
        <td>${escapeHtml(a.message)}</td>
        <td>${a.acknowledged ? "Đã xác nhận" : "Chưa xác nhận"}</td>
        <td>${
          a.acknowledged
            ? ""
            : `<button class="btn btn-xs btn-primary ack-btn" data-id="${a.id}">Xác nhận</button>`
        }</td>
      </tr>`
      )
      .join("");

    tbody.querySelectorAll(".ack-btn").forEach((btn) => {
      btn.addEventListener("click", () => handleAckAlert(Number(btn.dataset.id)));
    });
  }

  async function refreshOverviewData() {
    try {
      const [histRes, alertsRes] = await Promise.all([
        ApiClient.request("/api/temperature/history?limit=40"),
        ApiClient.request("/api/alerts?limit=20"),
      ]);
      const records = histRes.data || [];
      state.sampleCount = records.length;
      $("liveSampleCount").textContent = `${records.length} mẫu`;
      DashboardCharts.setLiveData(records, state.settings);

      const alerts = alertsRes.alerts || [];
      renderOverviewAlerts(alerts);
      renderActiveAlertsSummary(alerts.filter((a) => !a.acknowledged));
    } catch (err) {
      console.warn("Overview refresh failed:", err);
    }
  }

  async function handleAckAlert(alertId) {
    try {
      await ApiClient.request(`/api/alerts/${alertId}/acknowledge`, { method: "POST" });
      await refreshOverviewData();
    } catch (err) {
      alert(err.message);
    }
  }

  async function loadDevicesAndEvents() {
    try {
      const [devRes, evtRes] = await Promise.all([
        ApiClient.request("/api/devices"),
        ApiClient.request("/api/events?limit=60"),
      ]);
      const devs = devRes.devices || [];
      const grid = $("devicesGrid");
      if (!devs.length) {
        grid.innerHTML = '<div class="empty">Chưa có thiết bị nào gửi dữ liệu.</div>';
      } else {
        grid.innerHTML = devs
          .map(
            (d) => `
          <div class="device-card">
            <div class="device-head">
              <div>
                <strong>${escapeHtml(d.device_code)}</strong>
                <div class="muted">${escapeHtml(d.esp32_id)} · FW ${escapeHtml(d.firmware_version)}</div>
              </div>
              <span class="status-pill ${statusClass(d.wifi_status)}">Wi-Fi: ${escapeHtml(d.wifi_status)}</span>
            </div>
            <div class="device-kv">
              <div><span>Trạng thái CAN</span><strong class="status-pill ${statusClass(d.can_status)}">${escapeHtml(d.can_status)}</strong></div>
              <div><span>Trạng thái Bus TWAI</span><strong>${escapeHtml(d.bus_state)}</strong></div>
              <div><span>Cảm biến DHT11</span><strong>${escapeHtml(d.dht_status_text)}</strong></div>
              <div><span>Wi-Fi RSSI</span><strong>${d.rssi != null ? `${d.rssi} dBm` : "--"}</strong></div>
              <div><span>Mất khung / Lỗi RX</span><strong>${d.lost_frames} / ${d.rx_err_count}</strong></div>
              <div><span>Nhận lần cuối</span><strong>${escapeHtml(formatDateTime(d.last_seen))}</strong></div>
            </div>
          </div>`
          )
          .join("");
      }

      const events = evtRes.events || [];
      const evtBody = $("eventsTableBody");
      if (!events.length) {
        evtBody.innerHTML = '<tr><td colspan="4" class="empty">Chưa có sự kiện</td></tr>';
      } else {
        evtBody.innerHTML = events
          .map(
            (e) => `
          <tr>
            <td>${escapeHtml(formatDateTime(e.created_at))}</td>
            <td><code>${escapeHtml(e.event_type)}</code></td>
            <td>${escapeHtml(e.device_id || "-")}</td>
            <td>${escapeHtml(e.details)}</td>
          </tr>`
          )
          .join("");
      }
    } catch (err) {
      console.warn("Devices load error:", err);
    }
  }

  function handleWsMessage(msg) {
    if (msg.type === "snapshot") {
      applySettingsUI(msg.settings);
      if (msg.latest) renderReading(msg.latest);
      if (msg.devices && msg.devices.length) renderDeviceSummary(msg.devices[0]);
      renderActiveAlertsSummary(msg.active_alerts || []);
      return;
    }

    if (msg.type === "sensor_data") {
      renderReading(msg, true);
      renderDeviceSummary({
        wifi_status: msg.esp32_status || "ONLINE",
        can_status: msg.can_status,
        rssi: msg.rssi,
        firmware_version: msg.firmware_version,
        lost_frames: msg.lost_frames,
        rx_err_count: msg.rx_err_count,
      });
      DashboardCharts.pushLivePoint(msg, state.settings);
      state.sampleCount += 1;
      $("liveSampleCount").textContent = `${state.sampleCount} mẫu`;
      if (msg.alert) refreshOverviewData();
      if (state.activeView === "devices") loadDevicesAndEvents();
      return;
    }

    if (msg.type === "device_status") {
      renderDeviceSummary(msg.device);
      if (state.activeView === "devices") loadDevicesAndEvents();
      return;
    }

    if (msg.type === "alert_acknowledged") {
      refreshOverviewData();
      return;
    }

    if (msg.type === "settings_updated") {
      applySettingsUI(msg.settings);
    }
  }

  function bindEvents() {
    document.querySelectorAll(".nav-item").forEach((btn) => {
      btn.addEventListener("click", () => switchView(btn.dataset.view));
    });

    $("menuToggle").addEventListener("click", () => $("sidebar").classList.toggle("open"));

    const unlockAudio = () => {
      const ctx = getAudioContext();
      if (ctx && ctx.state === "running") {
        document.removeEventListener("pointerdown", unlockAudio);
        document.removeEventListener("keydown", unlockAudio);
      }
    };
    document.addEventListener("pointerdown", unlockAudio);
    document.addEventListener("keydown", unlockAudio);
    $("bellBtn").addEventListener("click", () => {
      alarm.soundOn = !alarm.soundOn;
      $("bellBtn").textContent = alarm.soundOn ? "🔔" : "🔕";
      $("bellBtn").classList.toggle("muted", !alarm.soundOn);
      $("bellBtn").title = alarm.soundOn ? "Chuông cảnh báo: BẬT" : "Chuông cảnh báo: TẮT";
      if (alarm.soundOn) playBellSound();
      if (alarm.active) ringOnce();
    });
    $("alarmDismiss").addEventListener("click", () => {
      alarm.dismissed = true;
      stopAlarm();
    });
    $("bannerDismiss").addEventListener("click", () => ($("alertBanner").style.display = "none"));
    $("refreshDevicesBtn").addEventListener("click", loadDevicesAndEvents);

    $("settingsForm").addEventListener("submit", async (e) => {
      e.preventDefault();
      try {
        const res = await ApiClient.request("/api/settings", {
          method: "PUT",
          body: {
            warning_threshold: Number($("setWarn").value),
            offline_timeout_s: Number($("setTimeout").value),
          },
        });
        applySettingsUI(res.settings);
        $("settingsMsg").textContent = "Đã lưu cấu hình thành công!";
        $("settingsMsg").className = "form-msg";
      } catch (err) {
        $("settingsMsg").textContent = err.message;
        $("settingsMsg").className = "form-msg error";
      }
    });
  }

  async function init() {
    updateClock();
    setInterval(updateClock, 1000);

    DashboardCharts.initLiveChart($("liveChart"), state.settings);
    DashboardCharts.drawGauge($("gaugeCanvas"), null, state.settings);

    bindEvents();
    try {
      const cfg = await ApiClient.request("/api/settings");
      applySettingsUI(cfg.settings);
    } catch {}
    await refreshOverviewData();

    ApiClient.connectDashboardWS(handleWsMessage, (cls, text) => {
      $("wsDot").className = `dot ${cls}`;
      $("wsLabel").textContent = text;
    });
  }

  document.addEventListener("DOMContentLoaded", init);
})();
