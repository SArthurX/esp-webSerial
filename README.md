# esp-webSerial

This project creates a WebSocket server on the ESP32. It reads data from a specific UART port and streams it directly to a web interface hosted on the ESP32. This is useful for debugging remote devices wirelessly.

Wi-Fi credentials are configured at runtime through a built-in AP provisioning web page and stored in NVS—no hardcoded SSID or password is required.

## Hardware Connection (Pinout)

Connect your target device (e.g., a sensor or another MCU) to the ESP32 as follows:

| ESP32 Pin | Function | Connection |
| - | - | - |
| GPIO 4 | UART TX (Transmit) | Connect to Target's RX |
| GPIO 5 | UART RX (Receive) | Connect to Target's TX |
| GND | Ground | Connect to Target's GND |

> Note: The baud rate is set to 115200. Ensure your target device matches this speed.

## Flash Online (Self-Hosted Web Flasher)

This repository includes a self-hosted Web Serial flasher powered by **ESP Web Tools** and deployed automatically to **GitHub Pages** on every release tag (`v*`).

1. Open your GitHub Pages Web Flasher URL (`https://<your-username>.github.io/esp-webSerial/`) in **Chrome** or **Edge**.
2. Plug in your ESP32 via USB and click **Connect & Flash ESP32**.
3. Select the ESP32 serial port and click **Install**—no manual `.bin` download or partition offset required.

> One-time GitHub setup: In your repository go to **Settings → Pages → Build and deployment → Source** and select **GitHub Actions**.

### Manual Single-File Flashing (Optional)

Every GitHub Release also attaches a pre-merged `esp-webSerial-esp32-<version>-merged.bin` file (bootloader + partition table + firmware). If you prefer offline flashing, flash that single file at offset **`0x0`**:

```bash
esptool.py --chip esp32 write_flash 0x0 esp-webSerial-esp32-<version>-merged.bin
```

## Build and Flash Locally

Use the ESP-IDF command line tool to build and upload the firmware:

1. Set the target (if not done yet):
   ```bash
   idf.py set-target esp32
   ```
2. Build the project:
   ```bash
   idf.py build
   ```
3. Flash and Monitor (replace `PORT` with your serial port, e.g., `COM3` or `/dev/ttyUSB0`):
   ```bash
   idf.py -p PORT flash monitor
   ```
4. (Optional) Export a single merged `.bin` locally for flashing at `0x0`:
   ```bash
   idf.py merge-bin -f raw -o esp-webSerial-merged.bin
   ```

> Optional: You can customize the provisioning AP hotspot name, AP password, and STA retry limit via `idf.py menuconfig` -> `ESP-WebSerial Wi-Fi Provisioning`.

## Release via CI/CD

Every push to `main` automatically triggers `.github/workflows/release.yml`:

1. Increments the latest `v*` tag by `+1` (e.g., `v2.0.0` -> `v2.0.1`) and pushes the new tag.
2. Builds the firmware using ESP-IDF v5.4 and merges it into a single `*-merged.bin` file.
3. Publishes a GitHub Release with the merged `.bin` attached.
4. Generates `manifest.json` and deploys the self-hosted Web Flasher (`web_flasher/`) + firmware to **GitHub Pages**.

If you want to bump a major or minor version manually (e.g., `v3.0.0`), you can still push a tag directly:

```bash
git tag v3.0.0
git push origin v3.0.0
```

You can also trigger a build and Pages deployment manually from the **Actions** tab (`workflow_dispatch`).

## Wi-Fi Configuration (First Boot / Fallback AP Mode)

1. When the ESP32 boots with no saved Wi-Fi credentials—or fails to connect to the saved network—it automatically starts an AP hotspot named **`ESP-WebSerial-Setup`** (open network by default).
2. Connect your phone or computer to **`ESP-WebSerial-Setup`**.
3. A captive portal should open automatically; if not, open **`http://192.168.4.1`** in your browser.
4. Click **Scan** to view nearby Wi-Fi networks, select your network, enter the password, and click **Save & Connect**.
5. The ESP32 saves the credentials to NVS and reboots to join your Wi-Fi network.

## How to Use

1. **Check IP Address**: Once connected to Wi-Fi, the ESP32 prints its IP address on the serial monitor:
   ```text
   I (1234) wifi_manager: Connected! Got IP: 192.168.1.105
   I (1244) web_server: Starting server on port: '80'
   ```
2. **Open Web Interface**: Open a browser and navigate to the IP address (e.g., `http://192.168.1.105`).
3. **View Serial Output**:
   - The status indicator turns green (`Connected`).
   - Any data received on GPIO 5 (RX) appears immediately in the browser terminal.
4. **Reconfigure Wi-Fi**: Click **Wi-Fi Setup** in the top-right corner (or visit `/wifi`) anytime to switch Wi-Fi networks or reset saved credentials.
