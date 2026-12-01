#include "../common/protocol.h"

#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static void test_layout_and_crc_standard(void)
{
    assert(HITBOX_PROTOCOL_VERSION == 1U);
    assert(sizeof(hitbox_packet_t) == 12U);
    assert(offsetof(hitbox_packet_t, magic) == 0U);
    assert(offsetof(hitbox_packet_t, seq_id) == 1U);
    assert(offsetof(hitbox_packet_t, flags) == 2U);
    assert(offsetof(hitbox_packet_t, battery_pct) == 3U);
    assert(offsetof(hitbox_packet_t, buttons) == 4U);
    assert(offsetof(hitbox_packet_t, lx) == 8U);
    assert(offsetof(hitbox_packet_t, ly) == 9U);
    assert(offsetof(hitbox_packet_t, reserved) == 10U);
    assert(offsetof(hitbox_packet_t, crc8) == 11U);

    const uint8_t check_input[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    assert(hitbox_crc8_maxim(check_input, sizeof(check_input)) == 0xA1U);
    assert(hitbox_crc8_maxim(NULL, 5U) == 0x00U);
}

static void check_golden_vector(const hitbox_packet_t *pkt, const uint8_t expected[SPI_FRAME_SIZE])
{
    uint8_t wire[SPI_FRAME_SIZE];
    hitbox_packet_t decoded;

    assert(hitbox_packet_encode(wire, pkt));
    assert(memcmp(wire, expected, SPI_FRAME_SIZE) == 0);

    memset(&decoded, 0, sizeof(decoded));
    assert(hitbox_packet_decode(&decoded, wire));
    assert(decoded.magic == PACKET_MAGIC_BYTE);
    assert(decoded.seq_id == pkt->seq_id);
    assert(decoded.flags == pkt->flags);
    assert(decoded.battery_pct == pkt->battery_pct);
    assert(decoded.buttons == pkt->buttons);
    assert(decoded.lx == pkt->lx);
    assert(decoded.ly == pkt->ly);
    assert(decoded.reserved == pkt->reserved);
    assert(decoded.crc8 == expected[SPI_FRAME_SIZE - 1U]);
    assert(hitbox_packet_verify(&decoded));
}

static void test_golden_vectors(void)
{
    /* Vector 1: idle heartbeat packet */
    const hitbox_packet_t v1 = {
        .magic = PACKET_MAGIC_BYTE,
        .seq_id = 0x00U,
        .flags = HITBOX_FLAG_HEARTBEAT,
        .battery_pct = 100U,
        .buttons = 0x00000000UL,
        .lx = 0,
        .ly = 0,
        .reserved = 0U,
        .crc8 = 0U,
    };
    const uint8_t exp1[SPI_FRAME_SIZE] = {
        0xA5U, 0x00U, 0x04U, 0x64U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x48U
    };
    check_golden_vector(&v1, exp1);

    /* Vector 2: active button bitmask + SOCD + tournament lock + 85% battery */
    const hitbox_packet_t v2 = {
        .magic = PACKET_MAGIC_BYTE,
        .seq_id = 0x2AU,
        .flags = (uint8_t)(HITBOX_FLAG_SOCD_MODE | HITBOX_FLAG_TOURNAMENT_LOCK),
        .battery_pct = 85U,
        .buttons = 0x00050A09UL,
        .lx = 0,
        .ly = 0,
        .reserved = 0U,
        .crc8 = 0U,
    };
    const uint8_t exp2[SPI_FRAME_SIZE] = {
        0xA5U, 0x2AU, 0x03U, 0x55U, 0x09U, 0x0AU, 0x05U, 0x00U, 0x00U, 0x00U, 0x00U, 0x4AU
    };
    check_golden_vector(&v2, exp2);

    /* Vector 3: negative/positive stick limits + all flags */
    const hitbox_packet_t v3 = {
        .magic = PACKET_MAGIC_BYTE,
        .seq_id = 0xFFU,
        .flags = (uint8_t)(HITBOX_FLAG_SOCD_MODE | HITBOX_FLAG_TOURNAMENT_LOCK
                         | HITBOX_FLAG_HEARTBEAT | HITBOX_FLAG_MODE_SWITCH),
        .battery_pct = 0U,
        .buttons = 0x800F000FUL,
        .lx = -128,
        .ly = 127,
        .reserved = 0U,
        .crc8 = 0U,
    };
    const uint8_t exp3[SPI_FRAME_SIZE] = {
        0xA5U, 0xFFU, 0x0FU, 0x00U, 0x0FU, 0x00U, 0x0FU, 0x80U, 0x80U, 0x7FU, 0x00U, 0xFDU
    };
    check_golden_vector(&v3, exp3);
}

static void test_corruption_and_null_guards(void)
{
    const uint8_t valid[SPI_FRAME_SIZE] = {
        0xA5U, 0x2AU, 0x03U, 0x55U, 0x09U, 0x0AU, 0x05U, 0x00U, 0x00U, 0x00U, 0x00U, 0x4AU
    };
    uint8_t bad[SPI_FRAME_SIZE];
    hitbox_packet_t pkt = {0};

    assert(!hitbox_packet_encode(NULL, &pkt));
    assert(!hitbox_packet_encode(bad, NULL));
    assert(!hitbox_packet_decode(NULL, valid));
    assert(!hitbox_packet_decode(&pkt, NULL));
    assert(!hitbox_packet_verify(NULL));

    /* Bad magic byte */
    memcpy(bad, valid, SPI_FRAME_SIZE);
    bad[0] = 0x5AU;
    assert(!hitbox_packet_decode(&pkt, bad));

    /* Bit flip in payload */
    memcpy(bad, valid, SPI_FRAME_SIZE);
    bad[4] ^= 0x01U;
    assert(!hitbox_packet_decode(&pkt, bad));

    /* Bit flip in CRC */
    memcpy(bad, valid, SPI_FRAME_SIZE);
    bad[11] ^= 0x01U;
    assert(!hitbox_packet_decode(&pkt, bad));

    /* Verify failure on mutated decoded struct */
    assert(hitbox_packet_decode(&pkt, valid));
    pkt.buttons ^= 0x01U;
    assert(!hitbox_packet_verify(&pkt));
    pkt.buttons ^= 0x01U;
    pkt.magic = 0x00U;
    assert(!hitbox_packet_verify(&pkt));
}


static void test_wire_boundaries(void)
{
    hitbox_packet_t packet = {.seq_id = 37}, saved;
    uint8_t frame[SPI_FRAME_SIZE];
    _Static_assert(_Alignof(hitbox_packet_t) == 1, "packed wire ABI");
    assert(PROTOCOL_VERSION == HITBOX_PROTOCOL_VERSION);
    for (size_t n = 0; n <= SPI_FRAME_SIZE + 1; ++n) {
        if (n == SPI_FRAME_SIZE) continue;
        assert(!hitbox_packet_encode_sized(frame, n, &packet));
        assert(!hitbox_packet_decode_sized(&packet, frame, n));
    }
    assert(hitbox_packet_encode_sized(frame, sizeof(frame), &packet));
    assert(hitbox_packet_decode_sized(&packet, frame, sizeof(frame)));
    saved = packet;
    for (size_t bit = 0; bit < 8 * sizeof(frame); ++bit) {
        frame[bit / 8] ^= 1u << (bit % 8);
        assert(!hitbox_packet_decode_sized(&packet, frame, sizeof(frame)));
        assert(memcmp(&saved, &packet, sizeof(saved)) == 0);
        frame[bit / 8] ^= 1u << (bit % 8);
    }
    const uint8_t invalid[][2] = {{2, 16}, {3, 101}, {10, 1}};
    for (size_t i = 0; i < sizeof(invalid)/sizeof(invalid[0]); ++i) {
        assert(hitbox_packet_encode(frame, &saved));
        frame[invalid[i][0]] = invalid[i][1];
        frame[11] = hitbox_crc8_maxim(frame, 11);
        assert(!hitbox_packet_decode(&packet, frame));
        assert(memcmp(&saved, &packet, sizeof(saved)) == 0);
    }
}

int main(void)
{
    test_wire_boundaries();
    test_layout_and_crc_standard();
    test_golden_vectors();
    test_corruption_and_null_guards();
    printf("protocol tests passed (frame size=%u, version=%u)\n",
           (unsigned int)SPI_FRAME_SIZE,
           (unsigned int)HITBOX_PROTOCOL_VERSION);
    return 0;
}
