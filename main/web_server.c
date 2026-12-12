#include "web_server.h"

#include "esp_http_server.h"
#include "esp_log.h"
#include <stdlib.h>
#include <string.h>

static const char *TAG = "web_server";
static httpd_handle_t server = NULL;
static int global_ws_fd = -1;

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");

extern const char style_css_start[] asm("_binary_style_css_start");
extern const char style_css_end[] asm("_binary_style_css_end");

extern const char app_js_start[] asm("_binary_app_js_start");
extern const char app_js_end[] asm("_binary_app_js_end");

static esp_err_t send_embedded_file(httpd_req_t *req, const char *start,
                                    const char *end, const char *content_type) {
  size_t len = (size_t)(end - start);
  if (len > 0 && start[len - 1] == '\0') {
    len--;
  }
  httpd_resp_set_type(req, content_type);
  return httpd_resp_send(req, start, (ssize_t)len);
}

static esp_err_t root_get_handler(httpd_req_t *req) {
  return send_embedded_file(req, index_html_start, index_html_end,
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

static esp_err_t ws_handler(httpd_req_t *req) {
  if (req->method == HTTP_GET) {
    ESP_LOGI(TAG, "Handshake done, the new connection is opened");
    global_ws_fd = httpd_req_to_sockfd(req);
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
    if (ret == ESP_OK) {
      ESP_LOGI(TAG, "Received packet with message: %s", ws_pkt.payload);
    }
    free(buf);
  }
  return ret;
}

void web_server_send_ws_message(const char *msg) {
  if (server == NULL || global_ws_fd == -1 || msg == NULL) {
    return;
  }

  httpd_ws_frame_t ws_pkt;
  memset(&ws_pkt, 0, sizeof(httpd_ws_frame_t));
  ws_pkt.payload = (uint8_t *)msg;
  ws_pkt.len = strlen(msg);
  ws_pkt.type = HTTPD_WS_TYPE_TEXT;

  esp_err_t ret = httpd_ws_send_frame_async(server, global_ws_fd, &ws_pkt);
  if (ret != ESP_OK) {
    ESP_LOGW(TAG, "WS send failed (%s), clearing client fd",
             esp_err_to_name(ret));
    global_ws_fd = -1;
  }
}

esp_err_t web_server_start(void) {
  if (server != NULL) {
    ESP_LOGI(TAG, "Web server already running");
    return ESP_OK;
  }

  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.max_uri_handlers = 12;

  ESP_LOGI(TAG, "Starting server on port: '%d'", config.server_port);
  esp_err_t ret = httpd_start(&server, &config);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Error starting server: %s", esp_err_to_name(ret));
    return ret;
  }

  const httpd_uri_t root_uri = {
      .uri = "/",
      .method = HTTP_GET,
      .handler = root_get_handler,
      .user_ctx = NULL,
  };
  const httpd_uri_t style_uri = {
      .uri = "/style.css",
      .method = HTTP_GET,
      .handler = style_get_handler,
      .user_ctx = NULL,
  };
  const httpd_uri_t app_js_uri = {
      .uri = "/app.js",
      .method = HTTP_GET,
      .handler = app_js_get_handler,
      .user_ctx = NULL,
  };
  const httpd_uri_t ws_uri = {
      .uri = "/ws",
      .method = HTTP_GET,
      .handler = ws_handler,
      .user_ctx = NULL,
      .is_websocket = true,
  };

  httpd_register_uri_handler(server, &root_uri);
  httpd_register_uri_handler(server, &style_uri);
  httpd_register_uri_handler(server, &app_js_uri);
  httpd_register_uri_handler(server, &ws_uri);

  return ESP_OK;
}

esp_err_t web_server_stop(void) {
  if (server == NULL) {
    return ESP_OK;
  }

  esp_err_t ret = httpd_stop(server);
  server = NULL;
  global_ws_fd = -1;
  return ret;
}
