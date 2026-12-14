#include "Gatt_Gap.h"

static const char *TAG = "GATT_GAP";

#define DEVICE_NAME         "ESP32_OTA_GW"
#define OTA_SVC_UUID        0x2026
#define OTA_CHR_CTRL_UUID   0x0012  // Notify: ESP32 -> Client
#define OTA_CHR_DATA_UUID   0x0011  // Write:  Client -> ESP32
#define MAX_BLE_FRAME_SIZE   512

static uint8_t s_own_addr_type;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;  // 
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
            return BLE_ATT_ERR_UNLIKELY;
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
    {
        .type              = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid              = BLE_UUID16_DECLARE(OTA_SVC_UUID),
        .characteristics   = (struct ble_gatt_chr_def[])
        {
            {
                .uuid       = BLE_UUID16_DECLARE(OTA_CHR_CTRL_UUID),
                .access_cb  = gatt_ota_access_cb,
                .val_handle = &s_ctrl_val_handle,
                .flags      = BLE_GATT_CHR_F_NOTIFY,
            },
            {
                .uuid       = BLE_UUID16_DECLARE(OTA_CHR_DATA_UUID),
                .access_cb  = gatt_ota_access_cb,
                .flags      = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
            },
            {0}
        },
    },
    {0}
};

//Xu ly su kien GAP (Ket noi, ngat ket noi, Subscribe Notify, thay doi MTU)
static int ble_gap_event_cb(struct ble_gap_event *event, void *arg)
{
    switch(event->type)
    {
        case BLE_GAP_EVENT_CONNECT:
            if(event->connect.status == 0)
            {
                s_conn_handle = event->connect.conn_handle;
                ESP_LOGI(TAG, "Client connected (conn_hanlde = %d)", s_conn_handle);
            }
            else
            {
                ble_app_advertise();
            }
            break;
        
        case BLE_GAP_EVENT_DISCONNECT:
            ESP_LOGI(TAG, "Client ngat ket noi (reason = %d)", event->disconnect.reason);
            s_conn_handle  = BLE_HS_CONN_HANDLE_NONE;
            s_notify_enable = false;
            if(s_disc_cb != NULL)
            {
                s_disc_cb();
            }
            ble_app_advertise();
            break;

        case BLE_GAP_EVENT_SUBSCRIBE:
            if(event->subscribe.attr_handle == s_ctrl_val_handle)
            {
                s_notify_enable = (event->subscribe.cur_notify != 0);
                ESP_LOGI(TAG, "Client %s Notify ACK/NACK", s_notify_enable ? "ON" : "OFF");
            }
            break;

        case BLE_GAP_EVENT_MTU:
            ESP_LOGI(TAG, "MTU update: %d bytes", event->mtu.value);
            break;

        default:
            break;
    }
    return 0;
}

static void ble_app_advertise(void)
{
    struct ble_hs_adv_fields fields;
    memset(&fields, 0, sizeof(fields));

    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name  = (uint8_t *)DEVICE_NAME;
    fields.name_len = strlen(DEVICE_NAME);
    fields.name_is_complete = 1;

    ble_gap_adv_set_fields(&fields);

    struct ble_gap_adv_params adv_params;
    memset (&adv_params, 0, sizeof(adv_params));
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;

    ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &adv_params, ble_gap_event_cb, NULL);
    ESP_LOGI(TAG, "Advertising with name: %s", DEVICE_NAME);
}

static void ble_on_sync(void)
{
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0, &s_own_addr_type);
    ble_app_advertise();
}

static void nimble_host_task(void *param)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void Gatt_Gap_Init(gatt_rx_data_cb_t rx_cb, gatt_disconnect_cb_t disc_cb)
{
    s_rx_cb   = rx_cb;
    s_disc_cb = disc_cb;

    ESP_ERROR_CHECK(nimble_port_init());

    ble_hs_cfg.sync_cb = ble_on_sync;
    ble_att_set_preferred_mtu(MAX_BLE_FRAME_SIZE);

    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set(DEVICE_NAME);

    ESP_ERROR_CHECK(ble_gatts_count_cfg(s_gatt_svcs));
    ESP_ERROR_CHECK(ble_gatts_add_svcs(s_gatt_svcs));

    nimble_port_freertos_init(nimble_host_task);
}

bool Gatt_Gap_SendNotify(const uint8_t *data, size_t len)
{
    if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE || !s_notify_enable || data == NULL || len == 0) {
        return false;
    }

    struct os_mbuf *om = ble_hs_mbuf_from_flat(data, len);
    if (om == NULL) {
        return false;
    }

    int rc = ble_gatts_notify_custom(s_conn_handle, s_ctrl_val_handle, om);
    return (rc == 0);
}
