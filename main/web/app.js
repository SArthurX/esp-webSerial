(() => {
  const wsProtocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
  const gateway = `${wsProtocol}//${window.location.host}/ws`;
  const MAX_LOG_LENGTH = 100000;

  let websocket = null;

  const statusEl = document.getElementById('status');
  const terminalEl = document.getElementById('terminal');
  const autoscrollEl = document.getElementById('autoscroll');
  const clearBtn = document.getElementById('clear-btn');

  function setStatus(text, className) {
    statusEl.textContent = text;
    statusEl.className = `status ${className}`;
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

  clearBtn.addEventListener('click', () => {
    terminalEl.textContent = '';
  });

  window.addEventListener('load', initWebSocket);
})();
