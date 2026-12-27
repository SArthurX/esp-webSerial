#include "wifi_manager.h"

#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdkconfig.h"
#include <stdlib.h>
#include <string.h>

#define NVS_NAMESPACE "wifi_cfg"
#define NVS_KEY_SSID "ssid"
#define NVS_KEY_PASS "pass"

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT BIT1
#define WIFI_STA_CONNECT_TIMEOUT_MS 15000

static const char *TAG = "wifi_manager";

static EventGroupHandle_t s_wifi_event_group = NULL;
static esp_netif_t *s_sta_netif = NULL;
static esp_netif_t *s_ap_netif = NULL;

static wifi_mgr_mode_t s_mode = WIFI_MGR_MODE_AP_CONFIG;
static bool s_sta_boot_connecting = false;
static int s_retry_count = 0;

static char s_current_ssid[WIFI_SSID_MAX_LEN + 1] = {0};
static char s_current_ip[16] = "0.0.0.0";

static bool load_credentials_from_nvs(char *ssid, size_t ssid_len,
                                      char *password, size_t pass_len) {
  nvs_handle_t handle;
  esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
  if (err != ESP_OK) {
    return false;
  }

  size_t s_len = ssid_len;
  err = nvs_get_str(handle, NVS_KEY_SSID, ssid, &s_len);
  if (err != ESP_OK || ssid[0] == '\0') {
    nvs_close(handle);
    return false;
  }

  size_t p_len = pass_len;
  err = nvs_get_str(handle, NVS_KEY_PASS, password, &p_len);
  if (err != ESP_OK) {
    password[0] = '\0';
  }

  nvs_close(handle);
  return true;
}

esp_err_t wifi_manager_save_credentials(const char *ssid,
                                        const char *password) {
  if (ssid == NULL || ssid[0] == '\0' || strlen(ssid) > WIFI_SSID_MAX_LEN) {
    return ESP_ERR_INVALID_ARG;
  }
  if (password != NULL && strlen(password) > WIFI_PASS_MAX_LEN) {
    return ESP_ERR_INVALID_ARG;
  }

  nvs_handle_t handle;
  esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to open NVS: %s", esp_err_to_name(err));
    return err;
  }

  err = nvs_set_str(handle, NVS_KEY_SSID, ssid);
  if (err == ESP_OK) {
    err = nvs_set_str(handle, NVS_KEY_PASS, password ? password : "");
  }
  if (err == ESP_OK) {
    err = nvs_commit(handle);
  }

  nvs_close(handle);
  if (err == ESP_OK) {
    ESP_LOGI(TAG, "Saved Wi-Fi credentials for SSID: %s", ssid);
  }
  return err;
}

esp_err_t wifi_manager_clear_credentials(void) {
  nvs_handle_t handle;
  esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
  if (err == ESP_ERR_NVS_NOT_FOUND) {
    return ESP_OK;
  }
  if (err != ESP_OK) {
    return err;
  }

  nvs_erase_key(handle, NVS_KEY_SSID);
  nvs_erase_key(handle, NVS_KEY_PASS);
  err = nvs_commit(handle);
  nvs_close(handle);

  ESP_LOGI(TAG, "Cleared saved Wi-Fi credentials");
  return err;
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data) {
  if (event_base == WIFI_EVENT) {
    switch (event_id) {
    case WIFI_EVENT_STA_START:
      if (s_sta_boot_connecting) {
        esp_wifi_connect();
      }
      break;

    case WIFI_EVENT_STA_DISCONNECTED:
      if (s_sta_boot_connecting) {
        if (s_retry_count < CONFIG_ESP_WIFI_STA_MAX_RETRY) {
          s_retry_count++;
          ESP_LOGI(TAG, "Retrying Wi-Fi connection (%d/%d)...", s_retry_count,
                   CONFIG_ESP_WIFI_STA_MAX_RETRY);
          esp_wifi_connect();
        } else {
          ESP_LOGW(TAG, "Failed to connect to Wi-Fi after %d retries",
                   CONFIG_ESP_WIFI_STA_MAX_RETRY);
          xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
        }
      } else if (s_mode == WIFI_MGR_MODE_STA) {
        ESP_LOGW(TAG, "Wi-Fi disconnected, attempting to reconnect...");
        esp_wifi_connect();
      }
      break;

    case WIFI_EVENT_AP_STACONNECTED: {
      wifi_event_ap_staconnected_t *event =
          (wifi_event_ap_staconnected_t *)event_data;
      ESP_LOGI(TAG, "Station " MACSTR " joined AP, AID=%d", MAC2STR(event->mac),
               event->aid);
      break;
    }

    case WIFI_EVENT_AP_STADISCONNECTED: {
      wifi_event_ap_stadisconnected_t *event =
          (wifi_event_ap_stadisconnected_t *)event_data;
      ESP_LOGI(TAG, "Station " MACSTR " left AP, AID=%d", MAC2STR(event->mac),
               event->aid);
      break;
    }

    default:
      break;
    }
  } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
    ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
    snprintf(s_current_ip, sizeof(s_current_ip), IPSTR,
             IP2STR(&event->ip_info.ip));
    ESP_LOGI(TAG, "Connected! Got IP: %s", s_current_ip);
    s_retry_count = 0;
    s_sta_boot_connecting = false;
    s_mode = WIFI_MGR_MODE_STA;
    xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
  }
}

static esp_err_t start_ap_config_mode(void) {
  s_sta_boot_connecting = false;
  s_mode = WIFI_MGR_MODE_AP_CONFIG;

  wifi_config_t ap_config = {0};
  const char *ap_ssid = CONFIG_ESP_AP_SSID;
  const char *ap_pass = CONFIG_ESP_AP_PASSWORD;

  size_t ssid_len = strlen(ap_ssid);
  if (ssid_len > WIFI_SSID_MAX_LEN) {
    ssid_len = WIFI_SSID_MAX_LEN;
  }
  memcpy(ap_config.ap.ssid, ap_ssid, ssid_len);
  ap_config.ap.ssid_len = (uint8_t)ssid_len;
  ap_config.ap.channel = 1;
  ap_config.ap.max_connection = 4;

  size_t pass_len = strlen(ap_pass);
  if (pass_len >= 8 && pass_len <= WIFI_PASS_MAX_LEN) {
    memcpy(ap_config.ap.password, ap_pass, pass_len);
    ap_config.ap.authmode = WIFI_AUTH_WPA2_PSK;
  } else {
    ap_config.ap.authmode = WIFI_AUTH_OPEN;
  }

  // Use APSTA so Wi-Fi scanning works while SoftAP is active
  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_config));
  ESP_ERROR_CHECK(esp_wifi_start());
  esp_wifi_set_ps(WIFI_PS_NONE);

  memcpy(s_current_ssid, ap_ssid, ssid_len);
  s_current_ssid[ssid_len] = '\0';

  esp_netif_ip_info_t ip_info;
  if (esp_netif_get_ip_info(s_ap_netif, &ip_info) == ESP_OK) {
    snprintf(s_current_ip, sizeof(s_current_ip), IPSTR, IP2STR(&ip_info.ip));
  } else {
    snprintf(s_current_ip, sizeof(s_current_ip), "192.168.4.1");
  }

  ESP_LOGI(TAG, "Started AP provisioning mode. SSID: '%s', IP: http://%s",
           s_current_ssid, s_current_ip);
  return ESP_OK;
}

esp_err_t wifi_manager_init(void) {
  s_wifi_event_group = xEventGroupCreate();
  if (s_wifi_event_group == NULL) {
    return ESP_ERR_NO_MEM;
  }

  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());

  s_sta_netif = esp_netif_create_default_wifi_sta();
  s_ap_netif = esp_netif_create_default_wifi_ap();

  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&cfg));

  ESP_ERROR_CHECK(esp_event_handler_instance_register(
      WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
  ESP_ERROR_CHECK(esp_event_handler_instance_register(
      IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

  char saved_ssid[WIFI_SSID_MAX_LEN + 1] = {0};
  char saved_pass[WIFI_PASS_MAX_LEN + 1] = {0};

  if (load_credentials_from_nvs(saved_ssid, sizeof(saved_ssid), saved_pass,
                                sizeof(saved_pass))) {
    ESP_LOGI(TAG, "Found saved Wi-Fi credentials for SSID: '%s'", saved_ssid);

    wifi_config_t sta_config = {0};
    size_t s_len = strlen(saved_ssid);
    if (s_len > WIFI_SSID_MAX_LEN) {
      s_len = WIFI_SSID_MAX_LEN;
    }
    memcpy(sta_config.sta.ssid, saved_ssid, s_len);

    size_t p_len = strlen(saved_pass);
    if (p_len > WIFI_PASS_MAX_LEN) {
      p_len = WIFI_PASS_MAX_LEN;
    }
    memcpy(sta_config.sta.password, saved_pass, p_len);
    sta_config.sta.threshold.authmode =
        (p_len > 0) ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;

    memcpy(s_current_ssid, saved_ssid, s_len);
    s_current_ssid[s_len] = '\0';

    s_retry_count = 0;
    s_sta_boot_connecting = true;
    xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT);

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE);

    EventBits_t bits = xEventGroupWaitBits(
        s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT, pdFALSE,
        pdFALSE, pdMS_TO_TICKS(WIFI_STA_CONNECT_TIMEOUT_MS));

    if (bits & WIFI_CONNECTED_BIT) {
      return ESP_OK;
    }

    ESP_LOGW(TAG, "Could not connect to '%s', switching to AP provisioning mode",
             saved_ssid);
    s_sta_boot_connecting = false;
    esp_wifi_disconnect();
    esp_wifi_stop();
  } else {
    ESP_LOGI(TAG, "No Wi-Fi credentials found in NVS, starting AP provisioning mode");
  }

  return start_ap_config_mode();
}

wifi_mgr_mode_t wifi_manager_get_mode(void) { return s_mode; }

bool wifi_manager_is_ap_mode(void) { return s_mode == WIFI_MGR_MODE_AP_CONFIG; }

void wifi_manager_get_ip_str(char *buf, size_t buf_len) {
  if (buf == NULL || buf_len == 0) {
    return;
  }
  snprintf(buf, buf_len, "%s", s_current_ip);
}

void wifi_manager_get_ssid(char *buf, size_t buf_len) {
  if (buf == NULL || buf_len == 0) {
    return;
  }
  snprintf(buf, buf_len, "%s", s_current_ssid);
}

esp_err_t wifi_manager_scan(wifi_scan_item_t *out_items, size_t max_items,
                            size_t *out_count) {
  if (out_items == NULL || out_count == NULL || max_items == 0) {
    return ESP_ERR_INVALID_ARG;
  }
  *out_count = 0;

  wifi_scan_config_t scan_cfg = {
      .ssid = NULL,
      .bssid = NULL,
      .channel = 0,
      .show_hidden = false,
      .scan_type = WIFI_SCAN_TYPE_ACTIVE,
  };

  esp_err_t err = esp_wifi_scan_start(&scan_cfg, true);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Wi-Fi scan start failed: %s", esp_err_to_name(err));
    return err;
  }

  uint16_t ap_num = 0;
  err = esp_wifi_scan_get_ap_num(&ap_num);
  if (err != ESP_OK || ap_num == 0) {
    return err;
  }

  uint16_t record_count = ap_num > WIFI_SCAN_MAX_AP ? WIFI_SCAN_MAX_AP : ap_num;
  wifi_ap_record_t *records =
      calloc(record_count, sizeof(wifi_ap_record_t));
  if (records == NULL) {
    return ESP_ERR_NO_MEM;
  }

  err = esp_wifi_scan_get_ap_records(&record_count, records);
  if (err != ESP_OK) {
    free(records);
    return err;
  }

  size_t count = 0;
  for (uint16_t i = 0; i < record_count; i++) {
    char ssid[WIFI_SSID_MAX_LEN + 1];
    memcpy(ssid, records[i].ssid, WIFI_SSID_MAX_LEN);
    ssid[WIFI_SSID_MAX_LEN] = '\0';

    if (ssid[0] == '\0') {
      continue;
    }

    // Deduplicate SSIDs (keep strongest RSSI)
    bool found = false;
    for (size_t j = 0; j < count; j++) {
      if (strcmp(out_items[j].ssid, ssid) == 0) {
        if (records[i].rssi > out_items[j].rssi) {
          out_items[j].rssi = records[i].rssi;
        }
        found = true;
        break;
      }
    }

    if (!found && count < max_items) {
      snprintf(out_items[count].ssid, sizeof(out_items[count].ssid), "%s",
               ssid);
      out_items[count].rssi = records[i].rssi;
      out_items[count].secured = (records[i].authmode != WIFI_AUTH_OPEN);
      count++;
    }
  }

  free(records);
  *out_count = count;
  return ESP_OK;
}
