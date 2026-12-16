idf_component_register(
    SRCS "main.c" "net.c" "ha.c" "ui.c" "camera.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_board_manager gen_bmgr_codes gc4023 p4_wireless
                  esp_wifi esp_netif esp_event nvs_flash esp_timer json
                  esp_http_server esp_driver_jpeg esp_driver_ppa esp_mm mbedtls)
