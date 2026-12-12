#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WIFI_SSID_MAX_LEN 32
#define WIFI_PASS_MAX_LEN 64
#define WIFI_SCAN_MAX_AP 20

typedef enum {
  WIFI_MGR_MODE_STA = 0,
  WIFI_MGR_MODE_AP_CONFIG,
} wifi_mgr_mode_t;

typedef struct {
  char ssid[WIFI_SSID_MAX_LEN + 1];
  int8_t rssi;
  bool secured;
} wifi_scan_item_t;

/**
 * Initialize Wi-Fi:
 * - Loads saved credentials from NVS.
 * - If credentials exist, tries to connect in STA mode.
 * - If no credentials exist or STA connection fails, falls back to AP+STA provisioning mode.
 */
esp_err_t wifi_manager_init(void);

wifi_mgr_mode_t wifi_manager_get_mode(void);
bool wifi_manager_is_ap_mode(void);
void wifi_manager_get_ip_str(char *buf, size_t buf_len);
void wifi_manager_get_ssid(char *buf, size_t buf_len);

esp_err_t wifi_manager_save_credentials(const char *ssid, const char *password);
esp_err_t wifi_manager_clear_credentials(void);

/**
 * Scan nearby Wi-Fi networks (deduplicated by SSID, keeping strongest RSSI).
 * Writes up to max_items entries into out_items and sets *out_count.
 */
esp_err_t wifi_manager_scan(wifi_scan_item_t *out_items, size_t max_items,
                            size_t *out_count);

#endif // WIFI_MANAGER_H
