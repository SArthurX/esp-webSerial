(() => {
  const deviceStatusEl = document.getElementById('device-status');
  const backLinkEl = document.getElementById('back-link');
  const scanBtn = document.getElementById('scan-btn');
  const scanStatusEl = document.getElementById('scan-status');
  const networkListEl = document.getElementById('network-list');
  const wifiForm = document.getElementById('wifi-form');
  const ssidInput = document.getElementById('ssid');
  const passInput = document.getElementById('password');
  const togglePassBtn = document.getElementById('toggle-pass-btn');
  const saveBtn = document.getElementById('save-btn');
  const resetBtn = document.getElementById('reset-btn');
  const formMessageEl = document.getElementById('form-message');

  function setMessage(text, type) {
    formMessageEl.textContent = text;
    formMessageEl.className = `message ${type || ''}`;
  }

  function signalLabel(rssi) {
    if (rssi >= -55) return 'Strong';
    if (rssi >= -70) return 'Good';
    if (rssi >= -82) return 'Fair';
    return 'Weak';
  }

  async function loadStatus() {
    try {
      const res = await fetch('/api/status');
      if (!res.ok) throw new Error('Status fetch failed');
      const data = await res.json();
      if (data.mode === 'ap') {
        deviceStatusEl.textContent = `AP Mode (${data.ssid}) - IP: ${data.ip}`;
        deviceStatusEl.className = 'status';
        backLinkEl.classList.add('hidden');
      } else {
        deviceStatusEl.textContent = `Connected to "${data.ssid}" - IP: ${data.ip}`;
        deviceStatusEl.className = 'status connected';
        backLinkEl.classList.remove('hidden');
      }
    } catch {
      deviceStatusEl.textContent = 'Unable to read device status';
      deviceStatusEl.className = 'status disconnected';
    }
  }

  async function scanNetworks() {
    scanBtn.disabled = true;
    scanStatusEl.textContent = 'Scanning nearby Wi-Fi networks...';
    networkListEl.innerHTML = '';

    try {
      const res = await fetch('/api/scan');
      if (!res.ok) throw new Error('Scan request failed');
      const data = await res.json();
      const networks = Array.isArray(data.networks) ? data.networks : [];

      if (networks.length === 0) {
        scanStatusEl.textContent = 'No Wi-Fi networks found. Try scanning again.';
        return;
      }

      networks.sort((a, b) => b.rssi - a.rssi);
      scanStatusEl.textContent = `Found ${networks.length} network(s). Click one to fill SSID.`;

      networks.forEach((net) => {
        const li = document.createElement('li');
        li.className = 'network-item';

        const nameSpan = document.createElement('span');
        nameSpan.className = 'network-ssid';
        nameSpan.textContent = net.ssid;

        const metaSpan = document.createElement('span');
        metaSpan.className = 'network-meta';
        const lockText = net.secured ? 'Secured' : 'Open';
        metaSpan.textContent = `${lockText} | ${signalLabel(net.rssi)} (${net.rssi} dBm)`;

        li.appendChild(nameSpan);
        li.appendChild(metaSpan);

        li.addEventListener('click', () => {
          ssidInput.value = net.ssid;
          if (net.secured) {
            passInput.focus();
          } else {
            passInput.value = '';
          }
          document.querySelectorAll('.network-item.selected').forEach((el) => {
            el.classList.remove('selected');
          });
          li.classList.add('selected');
        });

        networkListEl.appendChild(li);
      });
    } catch {
      scanStatusEl.textContent = 'Scan failed. Please try again.';
    } finally {
      scanBtn.disabled = false;
    }
  }

  togglePassBtn.addEventListener('click', () => {
    const isHidden = passInput.type === 'password';
    passInput.type = isHidden ? 'text' : 'password';
    togglePassBtn.textContent = isHidden ? 'Hide' : 'Show';
  });

  scanBtn.addEventListener('click', scanNetworks);

  wifiForm.addEventListener('submit', async (e) => {
    e.preventDefault();
    const ssid = ssidInput.value.trim();
    const password = passInput.value;

    if (!ssid) {
      setMessage('Please enter a Wi-Fi SSID.', 'error');
      return;
    }

    saveBtn.disabled = true;
    setMessage('Saving credentials...', '');

    try {
      const res = await fetch('/api/wifi', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ ssid, password }),
      });

      if (!res.ok) {
        const text = await res.text();
        throw new Error(text || 'Failed to save Wi-Fi credentials');
      }

      const data = await res.json();
      setMessage(
        data.message || 'Saved! Device is rebooting and connecting to Wi-Fi...',
        'success'
      );
    } catch (err) {
      setMessage(err.message || 'Error saving credentials.', 'error');
      saveBtn.disabled = false;
    }
  });

  resetBtn.addEventListener('click', async () => {
    if (!confirm('Clear saved Wi-Fi credentials and reboot into AP mode?')) {
      return;
    }
    resetBtn.disabled = true;
    setMessage('Clearing saved Wi-Fi credentials...', '');

    try {
      const res = await fetch('/api/wifi/reset', { method: 'POST' });
      if (!res.ok) throw new Error('Failed to reset Wi-Fi');
      const data = await res.json();
      setMessage(
        data.message || 'Credentials cleared. Rebooting into AP mode...',
        'success'
      );
    } catch (err) {
      setMessage(err.message || 'Reset failed.', 'error');
      resetBtn.disabled = false;
    }
  });

  window.addEventListener('load', () => {
    loadStatus();
    scanNetworks();
  });
})();
