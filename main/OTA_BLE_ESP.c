#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "Gatt_Gap.h"
#include "esp_partition.h"
#include "esp_log.h"

static const char *TAG = "OTA_main";

#define OTA_QUEUE_LEN     8
#define OTA_MAX_PKT_SIZE  512

#define SOF_START 0x01
#define SOF_DATA  0x02
#define SOF_END   0x03

#define RESP_ACK    0x06
#define RESP_NACK   0x15

// cau truc cua 1 goi tin 

// header 5 bytes dau cua goi tin
typedef struct __attribute__((packed))
{
    uint8_t  sof;
    uint16_t seq;
    uint16_t len;
}ota_hdr_t;

typedef struct __attribute__((packed))
{
    uint32_t total_size;
    uint32_t total_crc;
}ota_start_payload_t;

typedef struct __attribute__((packed))
{
    uint8_t  status;
    uint16_t seq;
}ota_resp_t;

// Trang thai may nap OTA
typedef enum
{
    OTA_STATE_IDLE = 0,
    OTA_STATE_RECEIVING,
    OTA_STATE_READY_TO_FORWARD
}ota_state_t;


//trang thai quan ly phien nap
typedef struct 
{
    ota_state_t            state;
    const esp_partition_t  *target_part;
    uint32_t               expected_size;
    uint32_t               expected_crc;
    uint32_t               received_bytes;
    uint16_t               expected_seq; 
}ota_session_t;

typedef struct 
{
    uint16_t len;
    uint8_t  data[OTA_MAX_PKT_SIZE];
}ota_packet_t;


static QueueHandle_t s_ota_queue = NULL;
static volatile bool s_ble_disconnected = false;

static void on_ble_data_recevied(const uint8_t *data, uint16_t len)
{
    if (data == NULL || len == 0 || len > OTA_MAX_PKT_SIZE)
    {
        ESP_LOGW(TAG, "Goi tin kich thuoc khong hop le: %u byte", len);
        return;
    }

    ota_packet_t pkt;
    memcpy(pkt.data, data, len);

    // day goi data vua nhan vao queue
    if(s_ota_queue != NULL)
    {
        if(xQueueSend(s_ota_queue, &pkt, pdMS_TO_TICKS(20)) != pdTRUE)
        {
            ESP_LOGE(TAG, "OTA Queue day bi loi: %u bytes", len);
        }
    }
}

// Callback duoc goi khi Client ngat ket noi BLE
static void on_ble_data_disconnect(void)
{
    ESP_LOGW(TAG, "MAT KET NOI BLE!!!");
    s_ble_disconnected = true;
}

// Task chay doc lap de lay tung goi queue ra xu ly
static void ota_process_task(void *arg)
{
    ota_packet_t pkt;
    while(1)
    {
        if(s_ble_disconnected)
        {
            s_ble_disconnected = false;
            xQueueReset(s_ota_queue);
            ESP_LOGI(TAG, "Da xoa cac goi tin tu Queue");
        }

        if(xQueueReceive(s_ota_queue, &pkt , pdMS_TO_TICKS(100)) != pdTRUE)
        {
            continue;
        }

        ESP_LOGI(TAG, "Da lay duoc goi tin tu Queue: %u bytes", pkt.len);
    }
}

static void erase_stm32_fw_buffer(void)
{
    const esp_partition_t *fw_buf_part = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, NULL);
    
    if(fw_buf_part == NULL)
    {
        ESP_LOGI(TAG, "Khong tim thay duoc vung nho OTA de luu FW");
        return;
    }

    ESP_LOGI(TAG, "Dang chuan bi vung nho luu FW: %lu bytes", fw_buf_part->size);
    ESP_ERROR_CHECK(esp_partition_erase_range(fw_buf_part, 0, fw_buf_part->size));
    ESP_LOGI(TAG, "Da chuan bi xong vung nho flash, san sang nhan FW STM32");

}

int main()
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    s_ota_queue = xQueueCreate(OTA_QUEUE_LEN, sizeof(ota_packet_t));
    configASSERT(s_ota_queue != NULL); // neu thieu RAM -> dung ngay tai dong nay

    erase_stm32_fw_buffer();

    Gatt_Gap_Init(on_ble_data_recevied, on_ble_data_disconnect);
    ESP_LOGI(TAG, "Da san sang nhan data tu Client");

    BaseType_t ret1 = xTaskCreate(ota_process_task, "ota_task", 4096, NULL, 5, NULL);
    configASSERT(ret == pdPASS);

    return 0;
}