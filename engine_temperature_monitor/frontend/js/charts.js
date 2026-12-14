"use strict";

const DashboardCharts = (() => {
  let liveChart = null;
  const MAX_LIVE_POINTS = 40;

  function statusColor(status) {
    return status === "NORMAL" ? "#22c55e" : "#ef4444";
  }

  function formatTimeLabel(isoStr) {
    if (!isoStr) return "--:--:--";
    const d = new Date(isoStr);
    if (Number.isNaN(d.getTime())) return String(isoStr).slice(11, 19);
    return d.toLocaleTimeString("vi-VN", { hour12: false });
  }

  function drawGauge(canvas, temp, settings) {
    if (!canvas) return;
    const ctx = canvas.getContext("2d");
    const w = canvas.width;
    const h = canvas.height;
    const cx = w / 2;
    const cy = h - 24;
    const radius = Math.min(w * 0.4, h * 0.72);
    const threshold = Number(settings.warning_threshold || 30);
    const maxScale = Math.max(50, Math.ceil((threshold + 20) / 10) * 10);

    ctx.clearRect(0, 0, w, h);

    const bands = [
      { from: 0, to: threshold, color: "#22c55e" },
      { from: threshold, to: maxScale, color: "#ef4444" },
    ];

    bands.forEach((b) => {
      const a1 = Math.PI + (Math.min(b.from, maxScale) / maxScale) * Math.PI;
      const a2 = Math.PI + (Math.min(b.to, maxScale) / maxScale) * Math.PI;
      if (a2 <= a1) return;
      ctx.beginPath();
      ctx.arc(cx, cy, radius, a1, a2);
      ctx.lineWidth = 20;
      ctx.strokeStyle = b.color + "55";
      ctx.stroke();
    });

    const value = Number.isFinite(temp) ? Math.max(0, Math.min(temp, maxScale)) : 0;
    const angle = Math.PI + (value / maxScale) * Math.PI;
    const activeColor = value >= threshold ? "#ef4444" : "#22c55e";

    if (Number.isFinite(temp)) {
      ctx.beginPath();
      ctx.arc(cx, cy, radius, Math.PI, angle);
      ctx.lineWidth = 20;
      ctx.strokeStyle = activeColor;
      ctx.lineCap = "round";
      ctx.stroke();
    }

    const nx = cx + (radius - 6) * Math.cos(angle);
    const ny = cy + (radius - 6) * Math.sin(angle);
    ctx.beginPath();
    ctx.moveTo(cx, cy);
    ctx.lineTo(nx, ny);
    ctx.lineWidth = 3;
    ctx.strokeStyle = "#f8fafc";
    ctx.lineCap = "round";
    ctx.stroke();

    ctx.beginPath();
    ctx.arc(cx, cy, 6, 0, Math.PI * 2);
    ctx.fillStyle = "#38bdf8";
    ctx.fill();

    ctx.fillStyle = "#8b9bb4";
    ctx.font = "11px Segoe UI";
    ctx.textAlign = "center";
    [0, Math.round(maxScale * 0.25), Math.round(maxScale * 0.5), Math.round(maxScale * 0.75), maxScale].forEach(
      (tick) => {
        const ta = Math.PI + (tick / maxScale) * Math.PI;
        ctx.fillText(
          `${tick}°`,
          cx + (radius + 20) * Math.cos(ta),
          cy + (radius + 20) * Math.sin(ta)
        );
      }
    );
  }

  function _thresholdDataset(len, settings) {
    const threshold = Number(settings.warning_threshold || 30);
    return {
      label: `Ngưỡng cảnh báo (${threshold}°C)`,
      data: Array(len).fill(threshold),
      borderColor: "#ef4444",
      borderWidth: 1.6,
      borderDash: [6, 4],
      pointRadius: 0,
      fill: false,
      yAxisID: "y",
    };
  }

  function initLiveChart(canvas, settings) {
    liveChart = new Chart(canvas.getContext("2d"), {
      type: "line",
      data: {
        labels: [],
        datasets: [
          {
            label: "Nhiệt độ (°C)",
            data: [],
            borderColor: "#38bdf8",
            backgroundColor: "rgba(56, 189, 248, 0.12)",
            borderWidth: 2.5,
            pointRadius: 3,
            tension: 0.3,
            fill: true,
            yAxisID: "y",
          },
          {
            label: "Độ ẩm (%RH)",
            data: [],
            borderColor: "#818cf8",
            borderWidth: 1.6,
            pointRadius: 1.5,
            tension: 0.3,
            fill: false,
            yAxisID: "y1",
          },
          _thresholdDataset(0, settings),
        ],
      },
      options: {
        responsive: true,
        maintainAspectRatio: false,
        animation: false,
        interaction: { mode: "index", intersect: false },
        plugins: {
          legend: { labels: { color: "#94a3b8", boxWidth: 14, font: { size: 11 } } },
        },
        scales: {
          x: {
            ticks: { color: "#8b9bb4", maxRotation: 0, autoSkip: true, maxTicksLimit: 8 },
            grid: { color: "rgba(36, 51, 77, 0.45)" },
          },
          y: {
            position: "left",
            min: 0,
            suggestedMax: 50,
            ticks: { color: "#38bdf8", callback: (v) => `${v}°C` },
            grid: { color: "rgba(36, 51, 77, 0.45)" },
          },
          y1: {
            position: "right",
            min: 0,
            max: 100,
            ticks: { color: "#818cf8", callback: (v) => `${v}%` },
            grid: { drawOnChartArea: false },
          },
        },
      },
    });
  }

  function _displayTemp(r) {
    const raw = Number(r.temperature);
    if (!Number.isFinite(raw)) return 0;
    if (Math.round((raw % 1) * 100) !== 0 || r.temp_avg == null) return raw;
    const avg = Number(r.temp_avg);
    if (!Number.isFinite(avg)) return raw;
    return Math.abs(raw - avg) < 1.0 ? avg : Number((0.75 * raw + 0.25 * avg).toFixed(1));
  }

  function syncThresholdLine(settings) {
    if (!liveChart) return;
    const threshold = Number(settings.warning_threshold || 30);
    const ds = liveChart.data.datasets[2];
    if (!ds) return;
    ds.label = `Ngưỡng cảnh báo (${threshold}°C)`;
    ds.data = Array(liveChart.data.labels.length).fill(threshold);
    liveChart.update("none");
  }

  function setLiveData(records, settings) {
    if (!liveChart) return;
    const recent = records.slice(-MAX_LIVE_POINTS);
    liveChart.data.labels = recent.map((r) => formatTimeLabel(r.created_at || r.timestamp));
    liveChart.data.datasets[0].data = recent.map((r) => _displayTemp(r));
    liveChart.data.datasets[1].data = recent.map((r) => r.humidity ?? null);
    syncThresholdLine(settings);
  }

  function pushLivePoint(point, settings) {
    if (!liveChart) return;
    liveChart.data.labels.push(formatTimeLabel(point.timestamp || point.created_at));
    liveChart.data.datasets[0].data.push(_displayTemp(point));
    liveChart.data.datasets[1].data.push(point.humidity ?? null);

    if (liveChart.data.labels.length > MAX_LIVE_POINTS) {
      liveChart.data.labels.shift();
      liveChart.data.datasets[0].data.shift();
      liveChart.data.datasets[1].data.shift();
    }
    syncThresholdLine(settings);
  }

  return {
    statusColor,
    drawGauge,
    initLiveChart,
    setLiveData,
    pushLivePoint,
    syncThresholdLine,
  };
})();
