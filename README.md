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

## Build and Flash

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

> Optional: You can customize the provisioning AP hotspot name, AP password, and STA retry limit via `idf.py menuconfig` -> `ESP-WebSerial Wi-Fi Provisioning`.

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
