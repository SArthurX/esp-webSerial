(() => {
  const wsProtocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
  const gateway = `${wsProtocol}//${window.location.host}/ws`;
  const MAX_LOG_LENGTH = 100000;

  let websocket = null;
  let copyTimer = null;
  let clearTimer = null;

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

  function initWebSocket() {
    setStatus('Connecting...', 'connecting');
    websocket = new WebSocket(gateway);

    websocket.onopen = () => {
      setStatus('Connected', 'connected');
    };

    websocket.onclose = () => {
      setStatus('Disconnected', 'disconnected');
      setTimeout(initWebSocket, 2000);
    };

    websocket.onerror = () => {
      websocket.close();
    };

    websocket.onmessage = onMessage;
  }

  function onMessage(event) {
    const isAtBottom =
      terminalEl.scrollHeight - terminalEl.scrollTop <= terminalEl.clientHeight + 30;

    terminalEl.appendChild(document.createTextNode(event.data));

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
