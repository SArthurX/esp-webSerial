idf_component_register(SRCS "main.c" "web_server.c" "wifi_manager.c" "dns_server.c"
                       PRIV_REQUIRES spi_flash esp_http_server nvs_flash esp_wifi driver esp_netif esp_event json lwip
                       INCLUDE_DIRS "."
                       EMBED_TXTFILES "web/index.html" "web/wifi_setup.html" "web/style.css" "web/app.js" "web/wifi.js")
