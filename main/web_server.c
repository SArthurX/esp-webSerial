#include "web_server.h"

#include "cJSON.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "wifi_manager.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#define WS_MAX_PENDING_BROADCASTS 16
#define WS_MAX_CLIENT_FDS 16

static const char *TAG = "web_server";
static httpd_handle_t server = NULL;
static atomic_int s_pending_broadcasts = 0;

typedef struct {
  size_t len;
  uint8_t data[];
} ws_broadcast_arg_t;

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");

extern const char wifi_setup_html_start[] asm("_binary_wifi_setup_html_start");
extern const char wifi_setup_html_end[] asm("_binary_wifi_setup_html_end");

extern const char style_css_start[] asm("_binary_style_css_start");
extern const char style_css_end[] asm("_binary_style_css_end");

extern const char app_js_start[] asm("_binary_app_js_start");
extern const char app_js_end[] asm("_binary_app_js_end");

extern const char wifi_js_start[] asm("_binary_wifi_js_start");
extern const char wifi_js_end[] asm("_binary_wifi_js_end");

static void delayed_restart_task(void *arg) {
  vTaskDelay(pdMS_TO_TICKS(1000));
  ESP_LOGI(TAG, "Restarting ESP32...");
  esp_restart();
}

static void schedule_restart(void) {
  xTaskCreate(delayed_restart_task, "restart_task", 2048, NULL, 5, NULL);
}

static esp_err_t send_embedded_file(httpd_req_t *req, const char *start,
                                    const char *end, const char *content_type) {
  size_t len = (size_t)(end - start);
  if (len > 0 && start[len - 1] == '\0') {
    len--;
  }
  httpd_resp_set_type(req, content_type);
  return httpd_resp_send(req, start, (ssize_t)len);
}

static esp_err_t send_json_response(httpd_req_t *req, cJSON *root) {
  char *json_str = cJSON_PrintUnformatted(root);
  if (json_str == NULL) {
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OOM");
    return ESP_ERR_NO_MEM;
  }
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  esp_err_t ret = httpd_resp_sendstr(req, json_str);
  free(json_str);
  return ret;
}

static esp_err_t root_get_handler(httpd_req_t *req) {
  if (wifi_manager_is_ap_mode()) {
    return send_embedded_file(req, wifi_setup_html_start, wifi_setup_html_end,
                              "text/html; charset=utf-8");
  }
  return send_embedded_file(req, index_html_start, index_html_end,
                            "text/html; charset=utf-8");
}

static esp_err_t wifi_page_get_handler(httpd_req_t *req) {
  return send_embedded_file(req, wifi_setup_html_start, wifi_setup_html_end,
                            "text/html; charset=utf-8");
}

static esp_err_t style_get_handler(httpd_req_t *req) {
  return send_embedded_file(req, style_css_start, style_css_end,
                            "text/css; charset=utf-8");
}

static esp_err_t app_js_get_handler(httpd_req_t *req) {
  return send_embedded_file(req, app_js_start, app_js_end,
                            "application/javascript; charset=utf-8");
}

static esp_err_t wifi_js_get_handler(httpd_req_t *req) {
  return send_embedded_file(req, wifi_js_start, wifi_js_end,
                            "application/javascript; charset=utf-8");
}

static esp_err_t api_status_get_handler(httpd_req_t *req) {
  char ip[16] = {0};
  char ssid[WIFI_SSID_MAX_LEN + 1] = {0};
  wifi_manager_get_ip_str(ip, sizeof(ip));
  wifi_manager_get_ssid(ssid, sizeof(ssid));

  cJSON *root = cJSON_CreateObject();
  if (root == NULL) {
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OOM");
    return ESP_ERR_NO_MEM;
  }

  cJSON_AddStringToObject(root, "mode", wifi_manager_is_ap_mode() ? "ap" : "sta");
  cJSON_AddStringToObject(root, "ssid", ssid);
  cJSON_AddStringToObject(root, "ip", ip);

  esp_err_t ret = send_json_response(req, root);
  cJSON_Delete(root);
  return ret;
}

static esp_err_t api_scan_get_handler(httpd_req_t *req) {
  wifi_scan_item_t *items = calloc(WIFI_SCAN_MAX_AP, sizeof(wifi_scan_item_t));
  if (items == NULL) {
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OOM");
    return ESP_ERR_NO_MEM;
  }

  size_t count = 0;
  esp_err_t err = wifi_manager_scan(items, WIFI_SCAN_MAX_AP, &count);
  if (err != ESP_OK) {
    free(items);
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                        "Wi-Fi scan failed");
    return err;
  }

  cJSON *root = cJSON_CreateObject();
  cJSON *arr = cJSON_AddArrayToObject(root, "networks");
  if (root == NULL || arr == NULL) {
    free(items);
    cJSON_Delete(root);
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OOM");
    return ESP_ERR_NO_MEM;
  }

  for (size_t i = 0; i < count; i++) {
    cJSON *net = cJSON_CreateObject();
    if (net == NULL) {
      continue;
    }
    cJSON_AddStringToObject(net, "ssid", items[i].ssid);
    cJSON_AddNumberToObject(net, "rssi", items[i].rssi);
    cJSON_AddBoolToObject(net, "secured", items[i].secured);
    cJSON_AddItemToArray(arr, net);
  }
  free(items);

  esp_err_t ret = send_json_response(req, root);
  cJSON_Delete(root);
  return ret;
}

static esp_err_t api_wifi_post_handler(httpd_req_t *req) {
  if (req->content_len <= 0 || req->content_len > 512) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid payload size");
    return ESP_FAIL;
  }

  char buf[513];
  int total_received = 0;
  while (total_received < req->content_len) {
    int ret = httpd_req_recv(req, buf + total_received,
                             req->content_len - total_received);
    if (ret <= 0) {
      if (ret == HTTPD_SOCK_ERR_TIMEOUT) {
        continue;
      }
      httpd_resp_send_err(req, HTTPD_408_REQ_TIMEOUT, "Request timeout");
      return ESP_FAIL;
    }
    total_received += ret;
  }
  buf[total_received] = '\0';

  cJSON *root = cJSON_Parse(buf);
  if (root == NULL) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
    return ESP_FAIL;
  }

  cJSON *ssid_item = cJSON_GetObjectItem(root, "ssid");
  cJSON *pass_item = cJSON_GetObjectItem(root, "password");

  if (!cJSON_IsString(ssid_item) || ssid_item->valuestring == NULL ||
      ssid_item->valuestring[0] == '\0') {
    cJSON_Delete(root);
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "SSID is required");
    return ESP_FAIL;
  }

  const char *ssid = ssid_item->valuestring;
  const char *password =
      (cJSON_IsString(pass_item) && pass_item->valuestring != NULL)
          ? pass_item->valuestring
          : "";

  esp_err_t err = wifi_manager_save_credentials(ssid, password);
  cJSON_Delete(root);

  if (err != ESP_OK) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                        "Invalid Wi-Fi credentials");
    return err;
  }

  cJSON *resp = cJSON_CreateObject();
  cJSON_AddStringToObject(resp, "status", "ok");
  cJSON_AddStringToObject(resp, "message",
                          "Wi-Fi saved. Device is rebooting to connect...");
  esp_err_t ret = send_json_response(req, resp);
  cJSON_Delete(resp);

  schedule_restart();
  return ret;
}

static esp_err_t api_wifi_reset_post_handler(httpd_req_t *req) {
  esp_err_t err = wifi_manager_clear_credentials();
  if (err != ESP_OK) {
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                        "Failed to clear credentials");
    return err;
  }

  cJSON *resp = cJSON_CreateObject();
  cJSON_AddStringToObject(resp, "status", "ok");
  cJSON_AddStringToObject(resp, "message",
                          "Wi-Fi credentials cleared. Rebooting to AP mode...");
  esp_err_t ret = send_json_response(req, resp);
  cJSON_Delete(resp);

  schedule_restart();
  return ret;
}

static esp_err_t send_captive_redirect(httpd_req_t *req) {
  char ip[16] = {0};
  wifi_manager_get_ip_str(ip, sizeof(ip));
  char location[32];
  snprintf(location, sizeof(location), "http://%s/", ip);

  httpd_resp_set_status(req, "302 Found");
  httpd_resp_set_hdr(req, "Location", location);
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, "Redirecting to Wi-Fi setup...",
                         HTTPD_RESP_USE_STRLEN);
}

static esp_err_t captive_portal_get_handler(httpd_req_t *req) {
  return send_captive_redirect(req);
}

static esp_err_t captive_portal_404_handler(httpd_req_t *req,
                                            httpd_err_code_t err) {
  (void)err;
  return send_captive_redirect(req);
}

static esp_err_t favicon_get_handler(httpd_req_t *req) {
  httpd_resp_set_status(req, "204 No Content");
  return httpd_resp_send(req, NULL, 0);
}

static esp_err_t ws_handler(httpd_req_t *req) {
  if (req->method == HTTP_GET) {
    ESP_LOGI(TAG, "Handshake done, the new connection is opened (fd=%d)",
             httpd_req_to_sockfd(req));
    return ESP_OK;
  }

  httpd_ws_frame_t ws_pkt;
  memset(&ws_pkt, 0, sizeof(httpd_ws_frame_t));
  ws_pkt.type = HTTPD_WS_TYPE_TEXT;

  esp_err_t ret = httpd_ws_recv_frame(req, &ws_pkt, 0);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "httpd_ws_recv_frame failed to get frame len: %s",
             esp_err_to_name(ret));
    return ret;
  }

  if (ws_pkt.len > 0) {
    uint8_t *buf = calloc(1, ws_pkt.len + 1);
    if (buf == NULL) {
      ESP_LOGE(TAG, "Failed to allocate memory for WS payload");
      return ESP_ERR_NO_MEM;
    }
    ws_pkt.payload = buf;
    ret = httpd_ws_recv_frame(req, &ws_pkt, ws_pkt.len);
    if (ret == ESP_OK && strcmp((const char *)ws_pkt.payload, "ping") != 0) {
      ESP_LOGI(TAG, "Received packet with message: %s", ws_pkt.payload);
    }
    free(buf);
  }
  return ret;
}

static void ws_broadcast_work(void *arg) {
  ws_broadcast_arg_t *msg = (ws_broadcast_arg_t *)arg;
  if (server != NULL && msg != NULL && msg->len > 0) {
    int client_fds[WS_MAX_CLIENT_FDS];
    size_t fds = WS_MAX_CLIENT_FDS;

    if (httpd_get_client_list(server, &fds, client_fds) == ESP_OK) {
      httpd_ws_frame_t ws_pkt = {
          .final = true,
          .fragmented = false,
          .type = HTTPD_WS_TYPE_BINARY,
          .payload = msg->data,
          .len = msg->len,
      };

      for (size_t i = 0; i < fds; i++) {
        int fd = client_fds[i];
        if (httpd_ws_get_fd_info(server, fd) == HTTPD_WS_CLIENT_WEBSOCKET) {
          esp_err_t ret = httpd_ws_send_frame_async(server, fd, &ws_pkt);
          if (ret != ESP_OK) {
            ESP_LOGW(TAG, "WS send failed on fd=%d (%s)", fd,
                     esp_err_to_name(ret));
          }
        }
      }
    }
  }

  free(msg);
  atomic_fetch_sub(&s_pending_broadcasts, 1);
}

void web_server_send_ws_data(const uint8_t *data, size_t len) {
  if (server == NULL || data == NULL || len == 0) {
    return;
  }

  if (atomic_load(&s_pending_broadcasts) >= WS_MAX_PENDING_BROADCASTS) {
    return;
  }

  ws_broadcast_arg_t *msg = malloc(sizeof(ws_broadcast_arg_t) + len);
  if (msg == NULL) {
    return;
  }
  msg->len = len;
  memcpy(msg->data, data, len);

  atomic_fetch_add(&s_pending_broadcasts, 1);
  if (httpd_queue_work(server, ws_broadcast_work, msg) != ESP_OK) {
    atomic_fetch_sub(&s_pending_broadcasts, 1);
    free(msg);
  }
}

esp_err_t web_server_start(void) {
  if (server != NULL) {
    ESP_LOGI(TAG, "Web server already running");
    return ESP_OK;
  }

  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.max_uri_handlers = 20;
  config.lru_purge_enable = true;
  config.keep_alive_enable = true;
  config.keep_alive_idle = 15;
  config.keep_alive_interval = 5;
  config.keep_alive_count = 3;

  ESP_LOGI(TAG, "Starting server on port: '%d'", config.server_port);
  esp_err_t ret = httpd_start(&server, &config);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Error starting server: %s", esp_err_to_name(ret));
    return ret;
  }

  const httpd_uri_t uris[] = {
      {.uri = "/", .method = HTTP_GET, .handler = root_get_handler},
      {.uri = "/wifi", .method = HTTP_GET, .handler = wifi_page_get_handler},
      {.uri = "/style.css", .method = HTTP_GET, .handler = style_get_handler},
      {.uri = "/app.js", .method = HTTP_GET, .handler = app_js_get_handler},
      {.uri = "/wifi.js", .method = HTTP_GET, .handler = wifi_js_get_handler},
      {.uri = "/favicon.ico",
       .method = HTTP_GET,
       .handler = favicon_get_handler},
      {.uri = "/api/status",
       .method = HTTP_GET,
       .handler = api_status_get_handler},
      {.uri = "/api/scan", .method = HTTP_GET, .handler = api_scan_get_handler},
      {.uri = "/api/wifi",
       .method = HTTP_POST,
       .handler = api_wifi_post_handler},
      {.uri = "/api/wifi/reset",
       .method = HTTP_POST,
       .handler = api_wifi_reset_post_handler},
      {.uri = "/ws",
       .method = HTTP_GET,
       .handler = ws_handler,
       .is_websocket = true},
  };

  for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
    httpd_register_uri_handler(server, &uris[i]);
  }

  if (wifi_manager_is_ap_mode()) {
    const httpd_uri_t captive_uris[] = {
        {.uri = "/hotspot-detect.html",
         .method = HTTP_GET,
         .handler = captive_portal_get_handler},
        {.uri = "/generate_204",
         .method = HTTP_GET,
         .handler = captive_portal_get_handler},
        {.uri = "/gen_204",
         .method = HTTP_GET,
         .handler = captive_portal_get_handler},
        {.uri = "/connecttest.txt",
         .method = HTTP_GET,
         .handler = captive_portal_get_handler},
        {.uri = "/ncsi.txt",
         .method = HTTP_GET,
         .handler = captive_portal_get_handler},
        {.uri = "/redirect",
         .method = HTTP_GET,
         .handler = captive_portal_get_handler},
    };
    for (size_t i = 0; i < sizeof(captive_uris) / sizeof(captive_uris[0]);
         i++) {
      httpd_register_uri_handler(server, &captive_uris[i]);
    }
    httpd_register_err_handler(server, HTTPD_404_NOT_FOUND,
                               captive_portal_404_handler);
  }

  return ESP_OK;
}

esp_err_t web_server_stop(void) {
  if (server == NULL) {
    return ESP_OK;
  }

  esp_err_t ret = httpd_stop(server);
  server = NULL;
  return ret;
}
