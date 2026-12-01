#ifndef HITBOX_COMMON_PROTOCOL_H
#define HITBOX_COMMON_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HITBOX_PROTOCOL_VERSION      1U
#define PROTOCOL_VERSION             HITBOX_PROTOCOL_VERSION
#define PACKET_MAGIC_BYTE            0xA5U
#define SPI_FRAME_SIZE               12U

#define HITBOX_FLAG_SOCD_MODE        (1U << 0)
#define HITBOX_FLAG_TOURNAMENT_LOCK  (1U << 1)
#define HITBOX_FLAG_HEARTBEAT        (1U << 2)
#define HITBOX_FLAG_MODE_SWITCH      (1U << 3)

typedef struct __attribute__((packed)) {
    uint8_t  magic;        /* 0xA5 */
    uint8_t  seq_id;       /* 0-255 rolling sequence ID */
    uint8_t  flags;        /* bit0: SOCD mode, bit1: tournament lock, bit2: heartbeat, bit3: mode switch */
    uint8_t  battery_pct;  /* 0-100 */
    uint32_t buttons;      /* bit0-3: Up/Down/Left/Right, bit4-19: actions/func */
    int8_t   lx;           /* reserved left stick X (default 0) */
    int8_t   ly;           /* reserved left stick Y (default 0) */
    uint8_t  reserved;     /* reserved, always 0 */
    uint8_t  crc8;         /* CRC-8/MAXIM over first 11 bytes */
} hitbox_packet_t;

#ifdef __cplusplus
static_assert(sizeof(hitbox_packet_t) == SPI_FRAME_SIZE, "hitbox_packet_t must be 12 bytes");
#else
_Static_assert(sizeof(hitbox_packet_t) == SPI_FRAME_SIZE, "hitbox_packet_t must be 12 bytes");
#endif

/* CRC-8/MAXIM (poly 0x31 reflected -> 0x8C, init 0x00, xorout 0x00). */
static inline uint8_t hitbox_crc8_maxim(const uint8_t *data, size_t len)
{
    uint8_t crc = 0x00U;
    if (data == NULL) {
        return 0x00U;
    }
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (unsigned int bit = 0; bit < 8U; ++bit) {
            if ((crc & 0x01U) != 0U) {
                crc = (uint8_t)((crc >> 1U) ^ 0x8CU);
            } else {
                crc = (uint8_t)(crc >> 1U);
            }
        }
    }
    return crc;
}

static inline int8_t hitbox_u8_to_i8(uint8_t v)
{
    return (v < 0x80U) ? (int8_t)v : (int8_t)((int16_t)v - 256);
}

static inline bool hitbox_packet_encode(uint8_t out[SPI_FRAME_SIZE], const hitbox_packet_t *pkt)
{
    if (out == NULL || pkt == NULL || pkt->battery_pct > 100U || (pkt->flags & 0xf0U) || pkt->reserved) {
        return false;
    }
    out[0]  = PACKET_MAGIC_BYTE;
    out[1]  = pkt->seq_id;
    out[2]  = pkt->flags;
    out[3]  = pkt->battery_pct;
    out[4]  = (uint8_t)(pkt->buttons & 0xFFU);
    out[5]  = (uint8_t)((pkt->buttons >> 8U) & 0xFFU);
    out[6]  = (uint8_t)((pkt->buttons >> 16U) & 0xFFU);
    out[7]  = (uint8_t)((pkt->buttons >> 24U) & 0xFFU);
    out[8]  = (uint8_t)pkt->lx;
    out[9]  = (uint8_t)pkt->ly;
    out[10] = pkt->reserved;
    out[11] = hitbox_crc8_maxim(out, SPI_FRAME_SIZE - 1U);
    return true;
}

static inline bool hitbox_packet_decode(hitbox_packet_t *out, const uint8_t raw[SPI_FRAME_SIZE])
{
    if (out == NULL || raw == NULL) {
        return false;
    }
    if (raw[0] != PACKET_MAGIC_BYTE || raw[3] > 100U || (raw[2] & 0xf0U) || raw[10]) {
        return false;
    }
    if (hitbox_crc8_maxim(raw, SPI_FRAME_SIZE - 1U) != raw[SPI_FRAME_SIZE - 1U]) {
        return false;
    }
    out->magic       = raw[0];
    out->seq_id      = raw[1];
    out->flags       = raw[2];
    out->battery_pct = raw[3];
    out->buttons     = ((uint32_t)raw[4])
                     | ((uint32_t)raw[5] << 8U)
                     | ((uint32_t)raw[6] << 16U)
                     | ((uint32_t)raw[7] << 24U);
    out->lx          = hitbox_u8_to_i8(raw[8]);
    out->ly          = hitbox_u8_to_i8(raw[9]);
    out->reserved    = raw[10];
    out->crc8        = raw[11];
    return true;
}


/* Use the sized entry points for transfers whose actual length comes from DMA. */
static inline bool hitbox_packet_decode_sized(hitbox_packet_t *out, const uint8_t *raw, size_t length)
{
    return length == SPI_FRAME_SIZE && hitbox_packet_decode(out, raw);
}

static inline bool hitbox_packet_encode_sized(uint8_t *out, size_t length, const hitbox_packet_t *pkt)
{
    return length == SPI_FRAME_SIZE && hitbox_packet_encode(out, pkt);
}

static inline bool hitbox_packet_verify(const hitbox_packet_t *pkt)
{
    uint8_t wire[SPI_FRAME_SIZE];
    if (pkt == NULL || pkt->magic != PACKET_MAGIC_BYTE) {
        return false;
    }
    if (!hitbox_packet_encode(wire, pkt)) {
        return false;
    }
    return wire[SPI_FRAME_SIZE - 1U] == pkt->crc8;
}

#ifdef __cplusplus
}
#endif

#endif /* HITBOX_COMMON_PROTOCOL_H */
