window.PYROSENTINEL_CONFIG = {
  API_BASE: window.location.origin,
  WS_URL: (window.location.protocol === "https:" ? "wss:" : "ws:") + "//" + window.location.host + "/ws/alerts"
};
