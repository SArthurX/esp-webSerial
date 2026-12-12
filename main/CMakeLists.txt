idf_component_register(SRCS "main.c" "web_server.c"
                       PRIV_REQUIRES spi_flash esp_http_server nvs_flash esp_wifi driver esp_netif esp_event
                       INCLUDE_DIRS "."
                       EMBED_TXTFILES "web/index.html" "web/style.css" "web/app.js")
