idf_component_register(SRCS "OTA_BLE_ESP.c"
                    INCLUDE_DIRS "."
                    REQUIRES Gatt_Gap esp_partition)
