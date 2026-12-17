idf_component_register(SRCS "app.c" "board.c" "font.c" "network.c" "market.c" "screen.c" "voice.c" "update.c" "usage.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_driver_gpio esp_driver_i2c esp_driver_i2s esp_driver_spi esp_lcd esp_event esp_http_client
                                     esp_http_server esp_netif esp_timer esp_wifi mbedtls nvs_flash lwip app_update esp_app_format esp_https_ota
                       EMBED_FILES "stock_font.bin" "clock_digits.bin" "gbk_table.bin" "setup.html" "morning.pcm" "noon.pcm")
