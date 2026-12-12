#include "dns_server.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "soc/soc_caps.h"
#include "web_server.h"
#include "wifi_manager.h"
#include <stdio.h>
#include <stdlib.h>

#if SOC_UART_HP_NUM > 2
#define UART_PORT_NUM UART_NUM_2
#else
#define UART_PORT_NUM UART_NUM_1
#endif
#define TX_PIN 4
#define RX_PIN 5
#define UART_BAUD_RATE 115200
#define BUF_SIZE 1024

static const char *TAG = "web_serial";

static void init_uart(void) {
  uart_config_t uart_config = {
      .baud_rate = UART_BAUD_RATE,
      .data_bits = UART_DATA_8_BITS,
      .parity = UART_PARITY_DISABLE,
      .stop_bits = UART_STOP_BITS_1,
      .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
      .source_clk = UART_SCLK_DEFAULT,
  };
  ESP_ERROR_CHECK(
      uart_driver_install(UART_PORT_NUM, BUF_SIZE * 2, 0, 0, NULL, 0));
  ESP_ERROR_CHECK(uart_param_config(UART_PORT_NUM, &uart_config));
  ESP_ERROR_CHECK(uart_set_pin(UART_PORT_NUM, TX_PIN, RX_PIN,
                               UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
}

static void rx_task(void *arg) {
  uint8_t *data = (uint8_t *)malloc(BUF_SIZE + 1);
  if (data == NULL) {
    ESP_LOGE(TAG, "Failed to allocate UART RX buffer");
    vTaskDelete(NULL);
    return;
  }

  while (1) {
    int rxBytes = uart_read_bytes(UART_PORT_NUM, data, BUF_SIZE,
                                  100 / portTICK_PERIOD_MS);
    if (rxBytes > 0) {
      data[rxBytes] = 0;
      web_server_send_ws_message((char *)data);
    }
  }
  free(data);
}

void app_main(void) {
  esp_err_t ret = nvs_flash_init();
  if (ret == ESP_ERR_NVS_NO_FREE_PAGES ||
      ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    ESP_ERROR_CHECK(nvs_flash_erase());
    ret = nvs_flash_init();
  }
  ESP_ERROR_CHECK(ret);

  init_uart();
  ESP_ERROR_CHECK(wifi_manager_init());

  if (wifi_manager_is_ap_mode()) {
    ESP_ERROR_CHECK(dns_server_start());
  }

  ESP_ERROR_CHECK(web_server_start());

  xTaskCreate(rx_task, "uart_rx_task", 4096, NULL, configMAX_PRIORITIES - 1,
              NULL);
}
