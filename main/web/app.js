(() => {
  const wsProtocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
  const gateway = `${wsProtocol}//${window.location.host}/ws`;
  const MAX_LOG_LENGTH = 100000;
  const HEARTBEAT_INTERVAL_MS = 15000;
  const RECONNECT_DELAY_MS = 2000;

  let websocket = null;
  let reconnectTimer = null;
  let heartbeatTimer = null;
  let copyTimer = null;
  let clearTimer = null;
  const decoder = new TextDecoder('utf-8', { fatal: false });

  const statusEl = document.getElementById('status');
  const terminalEl = document.getElementById('terminal');
  const autoscrollEl = document.getElementById('autoscroll');
  const copyBtn = document.getElementById('copy-btn');
  const clearBtn = document.getElementById('clear-btn');

  function setStatus(text, className) {
    statusEl.textContent = text;
    statusEl.className = `status ${className}`;
  }

  function flashButton(button, message, defaultLabel, durationMs, timerSetter) {
    button.textContent = message;
    const id = setTimeout(() => {
      button.textContent = defaultLabel;
    }, durationMs);
    timerSetter(id);
  }

  async function copyToClipboard(text) {
    if (navigator.clipboard && window.isSecureContext) {
      await navigator.clipboard.writeText(text);
      return;
    }

    const textarea = document.createElement('textarea');
    textarea.value = text;
    textarea.setAttribute('readonly', '');
    textarea.style.position = 'fixed';
    textarea.style.top = '-9999px';
    textarea.style.left = '-9999px';
    document.body.appendChild(textarea);
    textarea.select();

    const ok = document.execCommand('copy');
    document.body.removeChild(textarea);
    if (!ok) {
      throw new Error('execCommand copy failed');
    }
  }

  function stopHeartbeat() {
    if (heartbeatTimer) {
      clearInterval(heartbeatTimer);
      heartbeatTimer = null;
    }
  }

  function startHeartbeat() {
    stopHeartbeat();
    heartbeatTimer = setInterval(() => {
      if (websocket && websocket.readyState === WebSocket.OPEN) {
        websocket.send('ping');
      }
    }, HEARTBEAT_INTERVAL_MS);
  }

  function scheduleReconnect() {
    if (reconnectTimer) return;
    reconnectTimer = setTimeout(() => {
      reconnectTimer = null;
      initWebSocket();
    }, RECONNECT_DELAY_MS);
  }

  function initWebSocket() {
    if (
      websocket &&
      (websocket.readyState === WebSocket.CONNECTING ||
        websocket.readyState === WebSocket.OPEN)
    ) {
      return;
    }

    setStatus('Connecting...', 'connecting');
    const ws = new WebSocket(gateway);
    ws.binaryType = 'arraybuffer';
    websocket = ws;

    ws.onopen = () => {
      if (websocket !== ws) return;
      setStatus('Connected', 'connected');
      startHeartbeat();
    };

    ws.onclose = () => {
      if (websocket !== ws) return;
      stopHeartbeat();
      setStatus('Disconnected', 'disconnected');
      scheduleReconnect();
    };

    ws.onerror = () => {
      if (websocket !== ws) return;
      ws.close();
    };

    ws.onmessage = onMessage;
  }

  function onMessage(event) {
    const text =
      typeof event.data === 'string'
        ? event.data
        : decoder.decode(event.data, { stream: true });
    if (!text) return;

    const isAtBottom =
      terminalEl.scrollHeight - terminalEl.scrollTop <= terminalEl.clientHeight + 30;

    terminalEl.appendChild(document.createTextNode(text));

    if (terminalEl.textContent.length > MAX_LOG_LENGTH) {
      const currentText = terminalEl.textContent;
      terminalEl.textContent = currentText.substring(
        currentText.length - Math.floor(MAX_LOG_LENGTH * 0.8)
      );
    }

    if (autoscrollEl.checked && isAtBottom) {
      terminalEl.scrollTop = terminalEl.scrollHeight;
    }
  }

  copyBtn.addEventListener('click', async () => {
    if (copyTimer) clearTimeout(copyTimer);
    const text = terminalEl.textContent;
    if (!text) {
      flashButton(copyBtn, 'Empty', 'Copy Log', 1200, (id) => {
        copyTimer = id;
      });
      return;
    }

    try {
      await copyToClipboard(text);
      flashButton(copyBtn, 'Copied!', 'Copy Log', 1500, (id) => {
        copyTimer = id;
      });
    } catch {
      flashButton(copyBtn, 'Copy Failed', 'Copy Log', 1500, (id) => {
        copyTimer = id;
      });
    }
  });

  clearBtn.addEventListener('click', () => {
    if (clearTimer) clearTimeout(clearTimer);
    terminalEl.textContent = '';
    flashButton(clearBtn, 'Cleared!', 'Clear Log', 1000, (id) => {
      clearTimer = id;
    });
  });

  window.addEventListener('load', initWebSocket);
})();
