#include "Crc32.h"
#include <string.h>
#include "esp_crc.h"

uint32_t Crc32_Calculate(const uint8_t *data, size_t len)
{
    if (data == NULL || len == 0) {
        return 0;
    }
    // esp_rom_crc32_le su dung bang tra co san trong ROM ESP32,
    // tu dong xu ly Init = 0xFFFFFFFF va XorOut = 0xFFFFFFFF khi truyen crc = 0.
    return esp_rom_crc32_le(0, data, len);
}

void Crc32_StreamInit(crc32_ctx_t *ctx)
{
    if (ctx != NULL) {
        ctx->state = 0;
    }
}

void Crc32_StreamUpdate(crc32_ctx_t *ctx, const uint8_t *data, size_t len)
{
    if (ctx == NULL || data == NULL || len == 0) {
        return;
    }
    ctx->state = esp_rom_crc32_le(ctx->state, data, len);
}

uint32_t Crc32_StreamFinal(const crc32_ctx_t *ctx)
{
    if (ctx == NULL) {
        return 0;
    }
    return ctx->state;
}

bool Crc32_VerifyFrame(const uint8_t *frame, size_t frame_len)
{
    // Goi tin phai co it nhat 4 byte CRC32 o cuoi
    if (frame == NULL || frame_len <= sizeof(uint32_t)) {
        return false;
    }

    size_t body_len = frame_len - sizeof(uint32_t);

    // Trich xuat 4 byte Packet_CRC32 o cuoi khung (Little-Endian)
    uint32_t received_crc = 0;
    memcpy(&received_crc, &frame[body_len], sizeof(uint32_t));

    // Tinh lai CRC32 tren phan Header + Payload
    uint32_t computed_crc = esp_rom_crc32_le(0, frame, body_len);

    return (computed_crc == received_crc);
}