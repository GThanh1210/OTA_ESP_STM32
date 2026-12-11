#ifndef CRC32_H
#define CRC32_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

// Context dung cho tinh CRC32 cuon chieu (streaming) tren nhieu goi/block
typedef struct {
    uint32_t state;
} crc32_ctx_t;

/**
 * @brief Tinh CRC32 mot lan cho mot vung du lieu lien tuc.
 *        Khớp chuẩn IEEE 802.3 (Test vector "123456789" -> 0xCBF43926).
 */
uint32_t Crc32_Calculate(const uint8_t *data, size_t len);

/**
 * @brief Khoi tao context tinh CRC32 cuon chieu (streaming).
 */
void Crc32_StreamInit(crc32_ctx_t *ctx);

/**
 * @brief Nap them du lieu vao luong tinh CRC32.
 */
void Crc32_StreamUpdate(crc32_ctx_t *ctx, const uint8_t *data, size_t len);

/**
 * @brief Lay ket qua CRC32 cuoi cung cua luong du lieu.
 */
uint32_t Crc32_StreamFinal(const crc32_ctx_t *ctx);

/**
 * @brief Kiem tra tinh toan ven cua 1 khung goi tin OTA co dinh kem 4 byte CRC32 o cuoi.
 *        Cau truc goi: [Header + Payload (frame_len - 4 bytes)] + [Packet_CRC32 (4 bytes LE)]
 *
 * @param frame Con tro toi dau khung goi tin nhan duoc.
 * @param frame_len Tong do dai khung goi tin (bao gom ca 4 byte CRC32 o cuoi).
 * @return true neu CRC32 khop, false neu sai hoac goi qua ngan.
 */
bool Crc32_VerifyFrame(const uint8_t *frame, size_t frame_len);

#endif // CRC32_H