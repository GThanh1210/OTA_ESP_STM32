#include "Gatt_Gap.h"

static const char *TAG = "GATT_GAP";

#define DEVICE_NAME         "ESP32_OTA_GW"
#define OTA_SVC_UUID        "0x2026"
#define OTA_CHR_CTRL_UUID   "0x0012"  // Notify: ESP32 -> Client
#define OTA_CHR_DATA_UUID   "0x0011"  // Write:  Client -> ESP32
#define MAX_BLE_FRAME_SIZE   512

static uint8_t s_own_addr_type;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_ctrl_val_handle;
static bool s_notify_enable = false;

static gatt_rx_data_cb_t    s_rx_cb = NULL;
static gatt_disconnect_cb_t s_disc_cb = NULL;

static void ble_app_advertise(void);

//Callback nhan du lieu khi Client ghi vao Characteristic 0x0011
static int gatt_ota_access_cb(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    if(ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR)
    {
        uint16_t om_len = OS_MBUF_PKTLEN(ctxt->om);
        if(om_len == 0 || om_len > MAX_BLE_FRAME_SIZE)
        {
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        }

        uint8_t rx_buf[MAX_BLE_FRAME_SIZE];
        if(ble_hs_mbuf_to_flat(ctxt->om, rx_buf, MAX_BLE_FRAME_SIZE, NULL) != 0)
        {
            return BLE_AT T_ERR_UNLIKELY;
        }

        if(s_rx_cb != NULL)
        {
            s_rx_cb(rx_buf, om_len);
        }
        return 0;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

// Bang dich vu GATT
static const struct ble_gatt_svc_def s_gatt_svcs[] = 
{
    .type              = BLE_GATT_SVC_TYPE_PRIMARY,
    .uuid              = BLE_UUID16_DECLARE(OTA_SVC_UUID),
    .characteristics
}