# Every component updater.c includes: ESP-IDF 6 no longer hands `main` all components by default.
set(reqs esp_wifi esp_event esp_netif esp_timer app_update esp_app_format esp_partition spi_flash espcoredump
         esp_http_server mbedtls)
if(IDF_VERSION_MAJOR LESS 6)
    list(APPEND reqs json)  # cJSON: built in up to 5.x; ESP-IDF 6 gets espressif/cjson from idf_component.yml
endif()
idf_component_register(SRCS "updater.c" INCLUDE_DIRS "." PRIV_REQUIRES ${reqs})
