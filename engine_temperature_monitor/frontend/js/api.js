"use strict";

const ApiClient = (() => {
  async function request(path, options = {}) {
    const headers = { ...(options.headers || {}) };
    if (options.body && typeof options.body === "object" && !(options.body instanceof FormData)) {
      headers["Content-Type"] = "application/json";
      options.body = JSON.stringify(options.body);
    }

    const res = await fetch(path, { ...options, headers });
    const contentType = res.headers.get("content-type") || "";
    const data = contentType.includes("application/json") ? await res.json() : await res.text();
    if (!res.ok) {
      let msg = data && data.detail;
      if (Array.isArray(msg)) {
        msg = msg.map((d) => d.msg).join("; ");
      }
      const err = new Error(msg || `HTTP ${res.status}`);
      err.status = res.status;
      throw err;
    }
    return data;
  }

  function connectDashboardWS(onMessage, onStatusChange) {
    let ws = null;
    let reconnectTimer = null;
    let pingTimer = null;

    function connect() {
      const proto = window.location.protocol === "https:" ? "wss:" : "ws:";
      const url = `${proto}//${window.location.host}/ws/dashboard`;
      onStatusChange("wait", "Đang kết nối WS...");

      ws = new WebSocket(url);

      ws.onopen = () => {
        onStatusChange("ok", "WebSocket Live");
        if (reconnectTimer) {
          clearTimeout(reconnectTimer);
          reconnectTimer = null;
        }
        pingTimer = setInterval(() => {
          if (ws && ws.readyState === WebSocket.OPEN) {
            ws.send(JSON.stringify({ type: "ping" }));
          }
        }, 20000);
      };

      ws.onmessage = (evt) => {
        try {
          const msg = JSON.parse(evt.data);
          if (msg.type !== "pong") {
            onMessage(msg);
          }
        } catch (err) {
          console.warn("WS parse error", err);
        }
      };

      ws.onerror = () => {
        onStatusChange("err", "Lỗi kết nối WS");
      };

      ws.onclose = () => {
        clearInterval(pingTimer);
        onStatusChange("err", "Mất kết nối WS – thử lại...");
        reconnectTimer = setTimeout(connect, 3000);
      };
    }

    connect();
    return () => {
      clearInterval(pingTimer);
      clearTimeout(reconnectTimer);
      if (ws) ws.close();
    };
  }

  return {
    request,
    connectDashboardWS,
  };
})();
