#ifndef GATT_GAP_H
#define GATT_GAP_H

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"

#include "esp_log.h"
//#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

//Callback day mang du lieu tho nhan tu Client sang tang OTA
typedef void (*gatt_rx_data_cb_t)(const uint8_t *data, uint16_t len);

//Callback bao hieu Client vua ngat ket noi BLE de reset phien OTA
typedef void (*gatt_disconnect_cb_t)(void);

//Khoi tao ngan xep NimBLE, GAP Advertising va bang dich vu GATT
void Gatt_Gap_Init(gatt_rx_data_cb_t rx_cb, gatt_disconnect_cb_t disc_cb);

//Gui phan hoi Notify (ACK / NACK / DONE) nguoc len Client qua 0x1220
bool Gatt_Gap_SendNotify(const uint8_t *data, size_t len);

#endif