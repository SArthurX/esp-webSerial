#ifndef WEB_SERVER_H
#define WEB_SERVER_H

#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

esp_err_t web_server_start(void);
esp_err_t web_server_stop(void);
void web_server_send_ws_data(const uint8_t *data, size_t len);

#endif // WEB_SERVER_H
