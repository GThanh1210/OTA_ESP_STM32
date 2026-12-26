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
#include "esp_rom_crc.h"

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

static ota_session_t s_session = {0};
static ota_reset_session(void)
{
    s_session.state          = OTA_STATE_IDLE;
    s_session.expected_size  = 0; 
    s_session.expected_crc   = 0;
    s_session.received_bytes = 0;
    S_session.expected_seq   = 0; 
}

// XoA nho chuan bi cho cho FW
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

// Gui ACK/NACK ve dien thoai qua characteristic 0x0012
static void send_ota_response (uint8_t status, uint16_t seq)
{
    ota_resp_t resp =
    {
        .status = status,
        .seq    = seq
    };
    // thay ten ham nay dung voi ham gui Notify trong Gatt
    Gatt_Gap_SendNotify((const uint8_t *) &resp, sizeof(resp));
}

// Kiem tra chieu dai khung vs crc32 tung   
static bool ota_verify_packet(const ota_packet_t *pkt)
{
    // kich thuoc toi thieu: header(5B) + CRC32(4B)
    if(pkt->len < sizeof(ota_hdr_t) + sizeof(uint32_t))
    {
        return false;
    }

    const ota_hdr_t *hdr = (const ota_hdr_t *)pkt->data;

    // Kiem tra chieu dai thuc te voi hdr->len
    uint16_t expected_total = sizeof(ota_hdr_t)  hdr->len + sizeof(uint32_t);
    if(pkt->len != expected_total)
    {
        ESP_LOGW(TAG, "Sai di dai nhan %u, expected %u", pkt->len, expected_total);
        return false;
    }

    // Tinh CRC32 tren (header + payload) va so sanh voi 4 byte cuoi
    uint16_t data_len = sizeof(ota_hdr_t) + hdr->len;
    uint32_t recv_crc = 0;
    memcpy(&recv_crc, pkt->data + data_len, sizeof(uint32_t));

    // esp_rom_crc32_le(0, buf, len) 
    uint32_t calc_crc = esp_rom_crc32_le(0, pkt->data, data_len);

    if(calc_crc != recv_crc)
    {
        ESP_LOGW(TAG, "SAI CRC32 seq = %u: tinh crc32 = 0x%08lX nhan crc32 = 0x%08lX", 
                                    hdr->seq, (unsigned long)calc_crc, (unsigned long)recv_crc);
        return false;
    }

    return true;
}

static void on_ble_data_recevied(const uint8_t *data, uint16_t len)
{
    if (data == NULL || len == 0 || len > OTA_MAX_PKT_SIZE)
    {
        ESP_LOGW(TAG, "Goi tin kich thuoc khong hop le: %u byte", len);
        return;
    }

    ota_packet_t pkt;
    pkt.len = len;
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
    
    s_session.target_part = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, NULL);
    ota_reset_session();

    while(1)
    {
        if(s_ble_disconnected)
        {
            s_ble_disconnected = false;
            xQueueReset(s_ota_queue);
            ESP_LOGW(TAG, "Da xoa cac goi tin tu Queue");
        }

        if(xQueueReceive(s_ota_queue, &pkt , pdMS_TO_TICKS(100)) != pdTRUE)
        {
            continue;
        }

        // Verify khung va CRC32
        if(!ota_verify_packet(&pkt));
        {
            uint16_t seq = 0;
            if(pkt.len >= sizeof(ota_hdr_t))
            {
                seq = ((const ota_hdr_t *)pkt.data)->seq;
            }
            send_ota_response(RESP_NACK, seq);
            continue;
        }

        const ota_hdr_t *hdr = (const ota_hdr_t *)pkt.data;
        const uint8_t *payload = pkt.data + sizeof(ota_hdr_t);

        switch(hdr->sof)
        {
            case SOF_START:
            {
                if(hdr->len != sizeof(ota_start_payload_t) || s_session.target_part == NULL)
                {
                    send_ota_response(RESP_NACK, hdr->seq);
                    break;
                }

                ota_start_payload_t start; 
                memcpy(&start, payload, sizeof(start));

                if (start.total_size == 0 || start.total_size > s_session.target_part->size)
                {
                    ESP_LOGE(TAG, "Kich thuoc FW khong hop le: %lu bytes", (unsigned long)start.total_size);
                    send_ota_response(RESP_NACK, hdr->seq);
                    break;
                }

                ESP_LOGI(TAG, "Start: total_size = %lu bytes, total_crc = 0x%08lX", 
                                 (unsigned long) start.total_size, (unsigned long)start.total_crc);
                send_ota_response(RESP_NACK, hdr->seq);

                // Xoa du so sector can dung (lam tron la boi so cua 4096)
                uint32_t erase_size = (start.total_size + 4095U) & ~4095U;
                esp_err_t err = esp_partition_erase_range(s_session.target_part, 0, erase_size);
                if(err != ESP_OK)
                {
                    ESP_LOGE(TAG, "Loi xoa flash: %s", esp_err_to_name(err));
                    send_ota_response(RESP_NACK, hdr->seq);
                    break;
                }
                s_session.state          = OTA_STATE_RECEIVING;
                s_session.expected_size  = start.total_size;
                s_session.expected_crc   = start.total_crc;
                s_session.received_bytes = 0;
                s_session.expected_seq   = 1;  // goi data bat dau tu seq = 1

                send_ota_response(RESP_ACK, hdr->seq);
                break;
            }

            case SOF_DATA:
            {
                if (s_session.state != OTA_STATE_RECEIVING)
                {
                    send_ota_response(RESP_NACK, hdr->seq);
                    break;
                }

                if (hdr->seq != s_session.expected_seq)
                {
                    ESP_LOGE(TAG, "Sai thu tu goi: nhan %u, can %u", hdr->seq, s_session.expected_seq);
                    send_ota_response(RESP_NACK, hdr->seq);
                    break;
                }

                if (s_session.received_bytes + hdr->len > s_session.expected_size)
                {
                    ESP_LOGE(TAG, "Du lieu vuot qua data size");
                    ota_reset_session();
                    send_ota_response(RESP_NACK, hdr->seq);
                    break;
                }

                esp_err_t err = esp_partition_write(s_session.target_part, s_session.received_bytes, payload, hdr->len);
                if(err != ESP_OK)
                {
                    ESP_LOGE(TAG, "Loi ghi flash tai offset %lu: %s", (unsigned long)s_session.received_bytes, esp_err_to_name(err));
                    send_ota_response(RESP_NACK, hdr->seq);
                    break;
                }

                s_session.received_bytes += hdr->len;
                s_session.expected_seq++;

                ESP_LOGI(TAG, "DATA seq = %u OK(%lu/%lu bytes)", hdr->seq, (unsigned long)s_session.received_bytes,
                                                  (unsigned long)s_session.expected_size);
                send_ota_response(RESP_ACK, hdr->seq);
                break;
            }

            case SOF_END:
            {
                if (s_session.state != OTA_STATE_RECEIVING || s_session.received_bytes != s_session.expected_size)
                {
                    ESP_LOGE(TAG, "END loi: da nhan %lu/%lu bytes", 
                                                    (unsigned long) s_session.received_bytes,
                                                    (unsigned long) s_session.expected_size);
                    ota_reset_session();
                    send_ota_response(RESP_NACK, hdr->seq);
                    break;
                }
            }
        }

    }
}



void app_main()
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


    Gatt_Gap_Init(on_ble_data_recevied, on_ble_data_disconnect);
    ESP_LOGI(TAG, "Da san sang nhan data tu Client");

    BaseType_t ret1 = xTaskCreate(ota_process_task, "ota_task", 4096, NULL, 5, NULL);
    configASSERT(ret1 == pdPASS);


}