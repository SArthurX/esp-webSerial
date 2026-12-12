#include "dns_server.h"

#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include <string.h>

#define DNS_PORT 53
#define DNS_MAX_PACKET_LEN 512

static const char *TAG = "dns_server";
static TaskHandle_t s_dns_task = NULL;
static volatile bool s_running = false;

static uint32_t get_ap_ip_addr(void) {
  esp_netif_t *ap_netif = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
  if (ap_netif != NULL) {
    esp_netif_ip_info_t ip_info;
    if (esp_netif_get_ip_info(ap_netif, &ip_info) == ESP_OK) {
      return ip_info.ip.addr;
    }
  }
  return inet_addr("192.168.4.1");
}

static int build_dns_reply(uint8_t *buf, int req_len, size_t buf_size,
                           uint32_t ip_addr) {
  if (req_len < 12) {
    return -1;
  }

  // Skip QNAME labels safely
  int pos = 12;
  while (pos < req_len && buf[pos] != 0) {
    uint8_t label_len = buf[pos];
    if ((label_len & 0xC0) != 0) {
      return -1;
    }
    pos += label_len + 1;
  }
  // Need terminating 0x00 + QTYPE (2) + QCLASS (2)
  if (pos + 5 > req_len) {
    return -1;
  }
  int question_end = pos + 5;

  if ((size_t)(question_end + 16) > buf_size) {
    return -1;
  }

  // Response flags: standard response, no error
  buf[2] = 0x81;
  buf[3] = 0x80;
  // ANCOUNT = 1, NSCOUNT = 0, ARCOUNT = 0
  buf[6] = 0x00;
  buf[7] = 0x01;
  buf[8] = 0x00;
  buf[9] = 0x00;
  buf[10] = 0x00;
  buf[11] = 0x00;

  uint8_t *ans = &buf[question_end];
  ans[0] = 0xC0; // Pointer to QNAME at offset 12
  ans[1] = 0x0C;
  ans[2] = 0x00; // Type A
  ans[3] = 0x01;
  ans[4] = 0x00; // Class IN
  ans[5] = 0x01;
  ans[6] = 0x00; // TTL = 60s
  ans[7] = 0x00;
  ans[8] = 0x00;
  ans[9] = 0x3C;
  ans[10] = 0x00; // RDLENGTH = 4
  ans[11] = 0x04;
  memcpy(&ans[12], &ip_addr, 4);

  return question_end + 16;
}

static void dns_server_task(void *arg) {
  int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (sock < 0) {
    ESP_LOGE(TAG, "Failed to create DNS socket");
    s_running = false;
    s_dns_task = NULL;
    vTaskDelete(NULL);
    return;
  }

  struct timeval tv = {.tv_sec = 1, .tv_usec = 0};
  setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

  struct sockaddr_in server_addr = {0};
  server_addr.sin_family = AF_INET;
  server_addr.sin_addr.s_addr = htonl(INADDR_ANY);
  server_addr.sin_port = htons(DNS_PORT);

  if (bind(sock, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
    ESP_LOGE(TAG, "Failed to bind DNS socket to port %d", DNS_PORT);
    close(sock);
    s_running = false;
    s_dns_task = NULL;
    vTaskDelete(NULL);
    return;
  }

  uint32_t ap_ip = get_ap_ip_addr();
  uint8_t rx_buf[DNS_MAX_PACKET_LEN];
  ESP_LOGI(TAG, "Captive portal DNS server started on port %d", DNS_PORT);

  while (s_running) {
    struct sockaddr_in client_addr;
    socklen_t client_len = sizeof(client_addr);
    int len = recvfrom(sock, rx_buf, sizeof(rx_buf), 0,
                       (struct sockaddr *)&client_addr, &client_len);
    if (len > 0) {
      int reply_len = build_dns_reply(rx_buf, len, sizeof(rx_buf), ap_ip);
      if (reply_len > 0) {
        sendto(sock, rx_buf, reply_len, 0, (struct sockaddr *)&client_addr,
               client_len);
      }
    }
  }

  close(sock);
  s_dns_task = NULL;
  ESP_LOGI(TAG, "Captive portal DNS server stopped");
  vTaskDelete(NULL);
}

esp_err_t dns_server_start(void) {
  if (s_dns_task != NULL) {
    return ESP_OK;
  }
  s_running = true;
  BaseType_t ok =
      xTaskCreate(dns_server_task, "dns_server", 3072, NULL, 5, &s_dns_task);
  if (ok != pdPASS) {
    s_running = false;
    return ESP_ERR_NO_MEM;
  }
  return ESP_OK;
}

void dns_server_stop(void) { s_running = false; }
