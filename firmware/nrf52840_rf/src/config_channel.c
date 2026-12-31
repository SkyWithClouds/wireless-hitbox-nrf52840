#include "config_channel.h"
#include "protocol.h"
#include <string.h>

static uint8_t crc8(const uint8_t *data, size_t length)
{
    return hitbox_crc8_maxim(data, length);
}

bool cfg_frame_poll(uint8_t out[CFG_FRAME_SIZE])
{
    if (!out) return false;
    memset(out, 0, CFG_FRAME_SIZE);
    out[0] = CFG_MAGIC_POLL;
    out[CFG_FRAME_SIZE - 1] = crc8(out, CFG_FRAME_SIZE - 1);
    return true;
}

bool cfg_frame_fragment(uint8_t magic, uint8_t tid, uint8_t index,
                        const uint8_t *data, uint8_t out[CFG_FRAME_SIZE])
{
    if (!out || !data || tid == 0 || index >= CFG_FRAGMENT_COUNT ||
        (magic != CFG_MAGIC_REQUEST && magic != CFG_MAGIC_RESPONSE))
        return false;
    out[0] = magic;
    out[1] = tid;
    out[2] = index;
    memcpy(out + 3, data, 8);
    out[CFG_FRAME_SIZE - 1] = crc8(out, CFG_FRAME_SIZE - 1);
    return true;
}

cfg_frame_kind_t cfg_frame_parse(const uint8_t in[CFG_FRAME_SIZE],
                                 cfg_fragment_t *out)
{
    if (!in) return CFG_FRAME_INVALID;
    if (crc8(in, CFG_FRAME_SIZE - 1) != in[CFG_FRAME_SIZE - 1])
        return CFG_FRAME_INVALID;
    if (in[0] == CFG_MAGIC_POLL) {
        for (unsigned i = 1; i < CFG_FRAME_SIZE - 1; ++i)
            if (in[i] != 0) return CFG_FRAME_INVALID;
        return CFG_FRAME_POLL;
    }
    if (in[0] != CFG_MAGIC_REQUEST && in[0] != CFG_MAGIC_RESPONSE)
        return CFG_FRAME_INVALID;
    if (in[1] == 0 || in[2] >= CFG_FRAGMENT_COUNT)
        return CFG_FRAME_INVALID;
    if (out) {
        out->tid = in[1];
        out->index = in[2];
        memcpy(out->data, in + 3, 8);
    }
    return in[0] == CFG_MAGIC_REQUEST ? CFG_FRAME_REQUEST : CFG_FRAME_RESPONSE;
}

bool cfg_command_allowed(uint8_t cmd)
{
    return cmd == 0x01u || cmd == 0x02u || cmd == 0x03u ||
           cmd == 0x04u || cmd == 0x08u;
}

void cfg_reject_response(const uint8_t request[CFG_MESSAGE_SIZE],
                         uint8_t response[CFG_MESSAGE_SIZE])
{
    memset(response, 0, CFG_MESSAGE_SIZE);
    response[0] = (uint8_t)(request[0] | 0x80u);
    response[1] = request[1];
    response[2] = CFG_HID_STATUS_CMD;
}

bool cfg_response_matches(const uint8_t request[CFG_MESSAGE_SIZE],
                          const uint8_t response[CFG_MESSAGE_SIZE])
{
    uint16_t length = (uint16_t)(response[4] | ((uint16_t)response[5] << 8));
    return response[0] == (uint8_t)(request[0] | 0x80u) &&
           response[1] == request[1] && response[3] == 0 &&
           length <= 58u;
}

void cfg_assembler_reset(cfg_assembler_t *a)
{
    if (!a) return;
    a->active = false;
    a->tid = 0;
    a->mask = 0;
    memset(a->buf, 0, sizeof(a->buf));
}

cfg_feed_result_t cfg_assembler_feed(cfg_assembler_t *a, uint8_t magic,
                                     const uint8_t frame[CFG_FRAME_SIZE])
{
    cfg_fragment_t fragment;
    cfg_frame_kind_t kind = cfg_frame_parse(frame, &fragment);
    if (!a || (magic == CFG_MAGIC_REQUEST && kind != CFG_FRAME_REQUEST) ||
        (magic == CFG_MAGIC_RESPONSE && kind != CFG_FRAME_RESPONSE) ||
        (magic != CFG_MAGIC_REQUEST && magic != CFG_MAGIC_RESPONSE))
        return CFG_FEED_INVALID;
    if (a->active && a->tid != fragment.tid) {
        /* A different transaction ID discards any partial message. */
        a->active = false;
        a->mask = 0;
        memset(a->buf, 0, sizeof(a->buf));
    }
    if (!a->active) {
        a->active = true;
        a->tid = fragment.tid;
        a->mask = 0;
        memset(a->buf, 0, sizeof(a->buf));
    }
    memcpy(a->buf + (unsigned)fragment.index * 8u, fragment.data, 8);
    a->mask |= (uint8_t)(1u << fragment.index);
    if (a->mask == 0xffu) {
        a->active = false;
        return CFG_FEED_COMPLETE;
    }
    return CFG_FEED_ACCEPTED;
}

void cfg_tx_reset(cfg_tx_session_t *s)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
    cfg_assembler_reset(&s->req_asm);
}

bool cfg_tx_accept_request(cfg_tx_session_t *s,
                           const uint8_t frame[CFG_FRAME_SIZE],
                           uint8_t request[CFG_MESSAGE_SIZE], uint8_t *tid)
{
    cfg_fragment_t fragment;
    if (!s || !request || !tid ||
        cfg_frame_parse(frame, &fragment) != CFG_FRAME_REQUEST)
        return false;
    if (s->have_last && fragment.tid == s->last_tid) {
        if (memcmp(fragment.data,
                   s->last_request + (unsigned)fragment.index * 8u, 8) == 0)
            return false; /* Retransmitted fragment: never execute twice. */
        /* Same tid with different content can only be a fresh session after
         * a sender restart; drop the stale cache and assemble it afresh. */
        s->have_last = false;
        cfg_assembler_reset(&s->req_asm);
    }
    if (cfg_assembler_feed(&s->req_asm, CFG_MAGIC_REQUEST, frame) !=
        CFG_FEED_COMPLETE)
        return false;
    memcpy(request, s->req_asm.buf, CFG_MESSAGE_SIZE);
    *tid = s->req_asm.tid;
    return true;
}

void cfg_tx_respond(cfg_tx_session_t *s, uint8_t tid,
                    const uint8_t request[CFG_MESSAGE_SIZE],
                    const uint8_t response[CFG_MESSAGE_SIZE])
{
    if (!s || tid == 0) return;
    s->have_last = true;
    s->last_tid = tid;
    memcpy(s->last_request, request, CFG_MESSAGE_SIZE);
    memcpy(s->response, response, CFG_MESSAGE_SIZE);
    s->response_index = 0;
}

void cfg_tx_next_frame(cfg_tx_session_t *s, uint8_t out[CFG_FRAME_SIZE])
{
    if (s && s->have_last) {
        unsigned index = s->response_index % CFG_FRAGMENT_COUNT;
        if (cfg_frame_fragment(CFG_MAGIC_RESPONSE, s->last_tid,
                               (uint8_t)index,
                               s->response + index * 8u, out)) {
            s->response_index = (uint8_t)((index + 1u) % CFG_FRAGMENT_COUNT);
            return;
        }
    }
    cfg_frame_poll(out);
}

void cfg_bridge_reset(cfg_bridge_t *b)
{
    if (!b) return;
    memset(b, 0, sizeof(*b));
    cfg_assembler_reset(&b->req_asm);
    cfg_assembler_reset(&b->rsp_asm);
}

void cfg_bridge_on_spi_frame(cfg_bridge_t *b, const uint8_t frame[CFG_FRAME_SIZE])
{
    cfg_fragment_t fragment;
    if (!b || cfg_frame_parse(frame, &fragment) != CFG_FRAME_REQUEST)
        return;
    if (b->request_ready && fragment.tid != b->request_tid) {
        /* The next AT32 transaction started: stop serving old responses so
         * stale data can never be replayed into the new transaction. */
        b->request_ready = false;
        b->response_started = false;
        b->response_ready = false;
        b->rf_req_index = 0;
        b->spi_rsp_index = 0;
        cfg_assembler_reset(&b->rsp_asm);
    }
    if (cfg_assembler_feed(&b->req_asm, CFG_MAGIC_REQUEST, frame) !=
        CFG_FEED_COMPLETE)
        return;
    uint8_t tid = b->req_asm.tid;
    if (b->request_ready && b->request_tid == tid &&
        memcmp(b->request, b->req_asm.buf, CFG_MESSAGE_SIZE) == 0)
        return; /* Repeated complete request: keep current response. */
    b->request_ready = true;
    b->request_tid = tid;
    memcpy(b->request, b->req_asm.buf, CFG_MESSAGE_SIZE);
    b->response_started = false;
    b->response_ready = false;
    b->rf_req_index = 0;
    b->spi_rsp_index = 0;
    cfg_assembler_reset(&b->rsp_asm);
}

bool cfg_bridge_next_rf_request(cfg_bridge_t *b, uint8_t out[CFG_FRAME_SIZE])
{
    if (!b || !b->request_ready || b->response_started || b->response_ready)
        return false;
    unsigned index = b->rf_req_index % CFG_FRAGMENT_COUNT;
    if (!cfg_frame_fragment(CFG_MAGIC_REQUEST, b->request_tid, (uint8_t)index,
                            b->request + index * 8u, out))
        return false;
    b->rf_req_index = (uint8_t)((index + 1u) % CFG_FRAGMENT_COUNT);
    return true;
}

bool cfg_bridge_on_rf_frame(cfg_bridge_t *b, const uint8_t frame[CFG_FRAME_SIZE])
{
    cfg_fragment_t fragment;
    cfg_frame_kind_t kind = cfg_frame_parse(frame, &fragment);
    if (!b) return false;
    if (kind == CFG_FRAME_POLL)
        return b->request_ready && !b->response_started && !b->response_ready;
    if (kind != CFG_FRAME_RESPONSE) return false;
    if (b->request_ready && fragment.tid == b->request_tid &&
        !b->response_ready) {
        b->response_started = true;
        if (cfg_assembler_feed(&b->rsp_asm, CFG_MAGIC_RESPONSE, frame) ==
            CFG_FEED_COMPLETE) {
            if (cfg_response_matches(b->request, b->rsp_asm.buf)) {
                memcpy(b->response, b->rsp_asm.buf, CFG_MESSAGE_SIZE);
                b->response_ready = true;
                b->spi_rsp_index = 0;
            } else {
                /* Wrong cmd|128/seq: never forward mixed responses. */
                cfg_assembler_reset(&b->rsp_asm);
                b->response_started = false;
            }
        }
    }
    return b->request_ready && !b->response_started && !b->response_ready;
}

void cfg_bridge_next_spi_frame(cfg_bridge_t *b, uint8_t out[CFG_FRAME_SIZE])
{
    if (b && b->response_ready) {
        unsigned index = b->spi_rsp_index % CFG_FRAGMENT_COUNT;
        if (cfg_frame_fragment(CFG_MAGIC_RESPONSE, b->request_tid,
                               (uint8_t)index,
                               b->response + index * 8u, out)) {
            b->spi_rsp_index = (uint8_t)((index + 1u) % CFG_FRAGMENT_COUNT);
            return;
        }
    }
    cfg_frame_poll(out);
}
