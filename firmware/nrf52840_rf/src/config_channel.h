#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Wireless configuration link: fixed 12-byte fragments shared by the nRF TX,
 * the nRF RX bridge SPI link and (by contract) the AT32 receiver.
 * [magic, tid, index, data[8], crc8_maxim(first 11 bytes)] */
enum {
    CFG_FRAME_SIZE = 12,
    CFG_FRAGMENT_COUNT = 8,
    CFG_MESSAGE_SIZE = 64,
    CFG_MAGIC_POLL = 0xC0,
    CFG_MAGIC_REQUEST = 0xC1,
    CFG_MAGIC_RESPONSE = 0xC2,
    CFG_HID_STATUS_CMD = 5,
};

typedef enum {
    CFG_FRAME_INVALID = 0,
    CFG_FRAME_POLL,
    CFG_FRAME_REQUEST,
    CFG_FRAME_RESPONSE,
} cfg_frame_kind_t;

typedef struct {
    uint8_t tid;
    uint8_t index;
    uint8_t data[8];
} cfg_fragment_t;

typedef enum {
    CFG_FEED_INVALID = 0,
    CFG_FEED_ACCEPTED,
    CFG_FEED_COMPLETE,
} cfg_feed_result_t;

typedef struct {
    bool active;
    uint8_t tid;
    uint8_t mask;
    uint8_t buf[CFG_MESSAGE_SIZE];
} cfg_assembler_t;

bool cfg_frame_poll(uint8_t out[CFG_FRAME_SIZE]);
bool cfg_frame_fragment(uint8_t magic, uint8_t tid, uint8_t index,
                        const uint8_t *data, uint8_t out[CFG_FRAME_SIZE]);
cfg_frame_kind_t cfg_frame_parse(const uint8_t in[CFG_FRAME_SIZE],
                                 cfg_fragment_t *out);
bool cfg_command_allowed(uint8_t cmd);
void cfg_reject_response(const uint8_t request[CFG_MESSAGE_SIZE],
                         uint8_t response[CFG_MESSAGE_SIZE]);
bool cfg_response_matches(const uint8_t request[CFG_MESSAGE_SIZE],
                          const uint8_t response[CFG_MESSAGE_SIZE]);

void cfg_assembler_reset(cfg_assembler_t *a);
cfg_feed_result_t cfg_assembler_feed(cfg_assembler_t *a, uint8_t magic,
                                     const uint8_t frame[CFG_FRAME_SIZE]);

/* TX side: executes each complete request at most once per cached transaction,
 * then cycles its 64-byte response as 0xC2 fragments (or 0xC0 beacons). */
typedef struct {
    cfg_assembler_t req_asm;
    bool have_last;
    uint8_t last_tid;
    uint8_t last_request[CFG_MESSAGE_SIZE];
    uint8_t response[CFG_MESSAGE_SIZE];
    uint8_t response_index;
} cfg_tx_session_t;

void cfg_tx_reset(cfg_tx_session_t *s);
bool cfg_tx_accept_request(cfg_tx_session_t *s,
                           const uint8_t frame[CFG_FRAME_SIZE],
                           uint8_t request[CFG_MESSAGE_SIZE], uint8_t *tid);
void cfg_tx_respond(cfg_tx_session_t *s, uint8_t tid,
                    const uint8_t request[CFG_MESSAGE_SIZE],
                    const uint8_t response[CFG_MESSAGE_SIZE]);
void cfg_tx_next_frame(cfg_tx_session_t *s, uint8_t out[CFG_FRAME_SIZE]);

/* Bridge side: reassembles 0xC1 requests from AT32, forwards one fragment per
 * valid TX beacon/response, reassembles 0xC2 responses, and cycles the last
 * verified response back to AT32 until a new request arrives. */
typedef struct {
    cfg_assembler_t req_asm;
    cfg_assembler_t rsp_asm;
    bool request_ready;
    uint8_t request_tid;
    uint8_t request[CFG_MESSAGE_SIZE];
    bool response_started;
    bool response_ready;
    uint8_t response[CFG_MESSAGE_SIZE];
    uint8_t rf_req_index;
    uint8_t spi_rsp_index;
} cfg_bridge_t;

void cfg_bridge_reset(cfg_bridge_t *b);
void cfg_bridge_on_spi_frame(cfg_bridge_t *b, const uint8_t frame[CFG_FRAME_SIZE]);
bool cfg_bridge_next_rf_request(cfg_bridge_t *b, uint8_t out[CFG_FRAME_SIZE]);
bool cfg_bridge_on_rf_frame(cfg_bridge_t *b, const uint8_t frame[CFG_FRAME_SIZE]);
void cfg_bridge_next_spi_frame(cfg_bridge_t *b, uint8_t out[CFG_FRAME_SIZE]);
