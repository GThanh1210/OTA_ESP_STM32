idf_component_register(SRCS "OTA_BLE_ESP.c"
                    INCLUDE_DIRS "."
                    REQUIRES Gatt_Gap CRC32 esp_partition)
