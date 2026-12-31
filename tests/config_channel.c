#include "config_channel.h"
#include "protocol.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void put_request(uint8_t msg[CFG_MESSAGE_SIZE], uint8_t cmd, uint8_t seq,
                        uint8_t fill)
{
    memset(msg, 0, CFG_MESSAGE_SIZE);
    msg[0] = cmd;
    msg[1] = seq;
    for (unsigned i = 6; i < CFG_MESSAGE_SIZE; ++i)
        msg[i] = (uint8_t)(fill + i);
}

static void put_response(uint8_t msg[CFG_MESSAGE_SIZE], const uint8_t req[CFG_MESSAGE_SIZE],
                         uint8_t fill)
{
    memset(msg, 0, CFG_MESSAGE_SIZE);
    msg[0] = (uint8_t)(req[0] | 0x80u);
    msg[1] = req[1];
    msg[2] = 0;
    msg[4] = 8;
    for (unsigned i = 0; i < 8; ++i) msg[6 + i] = (uint8_t)(fill + i);
}

static void test_frames(void)
{
    uint8_t frame[CFG_FRAME_SIZE], data[8], copy[CFG_FRAME_SIZE];
    cfg_fragment_t frag;
    for (unsigned i = 0; i < 8; ++i) data[i] = (uint8_t)(0x10 + i);

    assert(cfg_frame_poll(frame));
    assert(frame[0] == CFG_MAGIC_POLL);
    for (unsigned i = 1; i < 11; ++i) assert(frame[i] == 0);
    assert(frame[11] == hitbox_crc8_maxim(frame, 11));
    assert(cfg_frame_parse(frame, &frag) == CFG_FRAME_POLL);

    memcpy(copy, frame, sizeof(copy));
    copy[3] = 1;
    copy[11] = hitbox_crc8_maxim(copy, 11);
    assert(cfg_frame_parse(copy, &frag) == CFG_FRAME_INVALID);

    assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 7, 3, data, frame));
    assert(frame[0] == CFG_MAGIC_REQUEST && frame[1] == 7 && frame[2] == 3);
    assert(!memcmp(frame + 3, data, 8));
    assert(frame[11] == hitbox_crc8_maxim(frame, 11));
    assert(cfg_frame_parse(frame, &frag) == CFG_FRAME_REQUEST);
    assert(frag.tid == 7 && frag.index == 3 && !memcmp(frag.data, data, 8));

    assert(cfg_frame_fragment(CFG_MAGIC_RESPONSE, 9, 7, data, frame));
    assert(cfg_frame_parse(frame, &frag) == CFG_FRAME_RESPONSE);
    assert(frag.tid == 9 && frag.index == 7);

    memcpy(copy, frame, sizeof(copy));
    copy[11] ^= 1;
    assert(cfg_frame_parse(copy, &frag) == CFG_FRAME_INVALID);
    assert(!cfg_frame_fragment(CFG_MAGIC_REQUEST, 0, 0, data, frame));
    assert(!cfg_frame_fragment(CFG_MAGIC_REQUEST, 1, 8, data, frame));
    assert(!cfg_frame_fragment(0xC3, 1, 0, data, frame));
    assert(!cfg_frame_fragment(CFG_MAGIC_POLL, 1, 0, data, frame));
}

static void test_commands(void)
{
    static const uint8_t allowed[] = {1, 2, 3, 4, 8};
    for (unsigned i = 0; i < sizeof(allowed); ++i)
        assert(cfg_command_allowed(allowed[i]));
    for (unsigned cmd = 0; cmd < 256; ++cmd) {
        bool ok = cmd == 1 || cmd == 2 || cmd == 3 || cmd == 4 || cmd == 8;
        assert(cfg_command_allowed((uint8_t)cmd) == ok);
    }
    uint8_t req[CFG_MESSAGE_SIZE], rsp[CFG_MESSAGE_SIZE], good[CFG_MESSAGE_SIZE];
    put_request(req, 6, 0x42, 1);
    cfg_reject_response(req, rsp);
    assert(rsp[0] == (6 | 0x80) && rsp[1] == 0x42 && rsp[2] == CFG_HID_STATUS_CMD);
    assert(cfg_response_matches(req, rsp));
    put_request(req, 3, 0x99, 2);
    put_response(good, req, 5);
    assert(cfg_response_matches(req, good));
    good[1] ^= 1;
    assert(!cfg_response_matches(req, good));
    put_response(good, req, 5);
    good[0] ^= 0x40;
    assert(!cfg_response_matches(req, good));
    put_response(good, req, 5);
    good[4] = 59;
    assert(!cfg_response_matches(req, good));
}

static void feed_message(cfg_assembler_t *a, uint8_t magic, uint8_t tid,
                         const uint8_t msg[CFG_MESSAGE_SIZE], unsigned order_mode)
{
    uint8_t frame[CFG_FRAME_SIZE];
    unsigned indexes[8];
    for (unsigned i = 0; i < 8; ++i) indexes[i] = i;
    if (order_mode == 1) { /* reverse */
        for (unsigned i = 0; i < 8; ++i) indexes[i] = 7u - i;
    } else if (order_mode == 2) { /* interleaved even then odd */
        for (unsigned i = 0; i < 8; ++i) indexes[i] = (i & 1u) ? (i / 2u) : (4u + i / 2u);
    }
    for (unsigned k = 0; k < 8; ++k) {
        unsigned i = indexes[k];
        assert(cfg_frame_fragment(magic, tid, (uint8_t)i, msg + i * 8u, frame));
        cfg_feed_result_t r = cfg_assembler_feed(a, magic, frame);
        if (k + 1 < 8) assert(r == CFG_FEED_ACCEPTED);
        else assert(r == CFG_FEED_COMPLETE);
    }
    assert(!memcmp(a->buf, msg, CFG_MESSAGE_SIZE) && a->tid == tid);
}

static void test_assembler(void)
{
    cfg_assembler_t a;
    uint8_t msg[CFG_MESSAGE_SIZE], frame[CFG_FRAME_SIZE];
    put_request(msg, 3, 1, 0x20);
    cfg_assembler_reset(&a);

    // Out-of-order and duplicate fragments complete exactly once.
    feed_message(&a, CFG_MAGIC_REQUEST, 5, msg, 1);
    cfg_assembler_reset(&a);
    assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 5, 2, msg + 16, frame));
    assert(cfg_assembler_feed(&a, CFG_MAGIC_REQUEST, frame) == CFG_FEED_ACCEPTED);
    assert(cfg_assembler_feed(&a, CFG_MAGIC_REQUEST, frame) == CFG_FEED_ACCEPTED); // duplicate
    assert(cfg_assembler_feed(&a, CFG_MAGIC_RESPONSE, frame) == CFG_FEED_INVALID);
    frame[11] ^= 1;
    assert(cfg_assembler_feed(&a, CFG_MAGIC_REQUEST, frame) == CFG_FEED_INVALID);
    frame[11] ^= 1;

    // A new transaction ID discards the old partial message, never mixes.
    uint8_t msg2[CFG_MESSAGE_SIZE];
    put_request(msg2, 2, 9, 0x70);
    uint8_t f2[CFG_FRAME_SIZE];
    assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 6, 0, msg2, f2));
    assert(cfg_assembler_feed(&a, CFG_MAGIC_REQUEST, f2) == CFG_FEED_ACCEPTED);
    assert(a.tid == 6 && a.mask == 1);
    for (unsigned i = 1; i < 8; ++i) {
        assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 6, (uint8_t)i, msg2 + i * 8u, f2));
        cfg_feed_result_t r = cfg_assembler_feed(&a, CFG_MAGIC_REQUEST, f2);
        if (i < 7) assert(r == CFG_FEED_ACCEPTED);
        else assert(r == CFG_FEED_COMPLETE);
    }
    assert(!memcmp(a.buf, msg2, CFG_MESSAGE_SIZE));
}

static void test_tx_session(void)
{
    cfg_tx_session_t tx;
    uint8_t req[CFG_MESSAGE_SIZE], rsp[CFG_MESSAGE_SIZE], out[CFG_MESSAGE_SIZE];
    uint8_t frame[CFG_FRAME_SIZE], next[CFG_FRAME_SIZE], tid = 0;
    put_request(req, 3, 0x22, 0x11);
    put_response(rsp, req, 0x40);
    cfg_tx_reset(&tx);
    cfg_tx_next_frame(&tx, next);
    assert(cfg_frame_parse(next, NULL) == CFG_FRAME_POLL);

    // Partial request produces no execution.
    for (unsigned i = 0; i < 7; ++i) {
        assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 0x33, (uint8_t)i, req + i * 8u, frame));
        assert(!cfg_tx_accept_request(&tx, frame, out, &tid));
    }
    assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 0x33, 7, req + 56, frame));
    assert(cfg_tx_accept_request(&tx, frame, out, &tid));
    assert(tid == 0x33 && !memcmp(out, req, CFG_MESSAGE_SIZE));
    assert(!cfg_tx_accept_request(&tx, frame, out, &tid)); // not executed again
    cfg_tx_respond(&tx, tid, req, rsp);

    // The response cycles 0..7 repeatedly.
    for (unsigned round = 0; round < 3; ++round) {
        for (unsigned i = 0; i < 8; ++i) {
            cfg_tx_next_frame(&tx, next);
            cfg_fragment_t f;
            assert(cfg_frame_parse(next, &f) == CFG_FRAME_RESPONSE);
            assert(f.tid == 0x33 && f.index == i);
            assert(!memcmp(f.data, rsp + i * 8u, 8));
        }
    }

    // Duplicate request fragments and a full duplicate request never re-run.
    for (unsigned i = 0; i < 8; ++i) {
        assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 0x33, (uint8_t)i, req + i * 8u, frame));
        assert(!cfg_tx_accept_request(&tx, frame, out, &tid));
    }

    // A new transaction replaces the cached response.
    uint8_t req2[CFG_MESSAGE_SIZE], rsp2[CFG_MESSAGE_SIZE];
    put_request(req2, 2, 0x23, 0x55);
    put_response(rsp2, req2, 0x80);
    for (unsigned i = 0; i < 8; ++i) {
        assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 0x34, (uint8_t)i, req2 + i * 8u, frame));
        bool done = cfg_tx_accept_request(&tx, frame, out, &tid);
        if (i < 7) assert(!done);
        else assert(done && tid == 0x34 && !memcmp(out, req2, CFG_MESSAGE_SIZE));
    }
    cfg_tx_respond(&tx, tid, req2, rsp2);
    cfg_tx_next_frame(&tx, next);
    cfg_fragment_t f;
    assert(cfg_frame_parse(next, &f) == CFG_FRAME_RESPONSE && f.tid == 0x34);

    // Same tid but different content is a fresh transaction, not a duplicate.
    uint8_t req3[CFG_MESSAGE_SIZE];
    put_request(req3, 2, 0x24, 0x66);
    for (unsigned i = 0; i < 8; ++i) {
        assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 0x34, (uint8_t)i, req3 + i * 8u, frame));
        bool done = cfg_tx_accept_request(&tx, frame, out, &tid);
        if (i < 7) assert(!done);
        else assert(done && tid == 0x34 && !memcmp(out, req3, CFG_MESSAGE_SIZE));
    }

    // Reset forgets cached commands/responses.
    cfg_tx_reset(&tx);
    cfg_tx_next_frame(&tx, next);
    assert(cfg_frame_parse(next, NULL) == CFG_FRAME_POLL);
    for (unsigned i = 0; i < 8; ++i) {
        assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 0x34, (uint8_t)i, req3 + i * 8u, frame));
        bool done = cfg_tx_accept_request(&tx, frame, out, &tid);
        if (i == 7) assert(done);
    }
    assert(!cfg_frame_fragment(CFG_MAGIC_REQUEST, 0, 0, req, frame));
    frame[1] = 0;
    frame[11] = hitbox_crc8_maxim(frame,11);
    assert(!cfg_tx_accept_request(&tx, frame, out, &tid));
}

static void test_bridge_session(void)
{
    cfg_bridge_t br;
    uint8_t req[CFG_MESSAGE_SIZE], rsp[CFG_MESSAGE_SIZE], bad[CFG_MESSAGE_SIZE];
    uint8_t frame[CFG_FRAME_SIZE], out[CFG_FRAME_SIZE];
    put_request(req, 3, 0x12, 0x21);
    put_response(rsp, req, 0x30);
    cfg_bridge_reset(&br);

    // Idle SPI polls are 0xC0 even while request fragments are arriving.
    cfg_bridge_next_spi_frame(&br, out);
    assert(cfg_frame_parse(out, NULL) == CFG_FRAME_POLL);

    // AT32 sends all 8 request fragments; a repeated fragment is harmless.
    for (unsigned i = 0; i < 8; ++i) {
        assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 0x0a, (uint8_t)i, req + i * 8u, frame));
        cfg_bridge_on_spi_frame(&br, frame);
        if (i == 3) cfg_bridge_on_spi_frame(&br, frame);
    }
    assert(br.request_ready && br.request_tid == 0x0a && !br.response_ready);
    assert(!memcmp(br.request, req, CFG_MESSAGE_SIZE));

    // Each valid TX beacon triggers exactly one request fragment.
    uint8_t poll[CFG_FRAME_SIZE];
    assert(cfg_frame_poll(poll));
    assert(cfg_bridge_on_rf_frame(&br, poll));
    for (unsigned i = 0; i < 8; ++i) {
        assert(cfg_bridge_next_rf_request(&br, out));
        cfg_fragment_t f;
        assert(cfg_frame_parse(out, &f) == CFG_FRAME_REQUEST);
        assert(f.tid == 0x0a && f.index == i);
        assert(!memcmp(f.data, req + i * 8u, 8));
    }
    assert(cfg_bridge_next_rf_request(&br, out));
    assert(cfg_frame_parse(out, NULL) == CFG_FRAME_REQUEST && out[2] == 0);

    // A repeated complete request does not clear the pending transaction.
    for (unsigned i = 0; i < 8; ++i) {
        assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 0x0a, (uint8_t)i, req + i * 8u, frame));
        cfg_bridge_on_spi_frame(&br, frame);
    }
    assert(br.request_ready && br.request_tid == 0x0a);

    // Wrong seq response is discarded; no bad data goes back to AT32.
    put_response(bad, req, 0x77);
    bad[1] ^= 1;
    for (unsigned i = 0; i < 8; ++i) {
        assert(cfg_frame_fragment(CFG_MAGIC_RESPONSE, 0x0a, (uint8_t)i, bad + i * 8u, frame));
        bool need = cfg_bridge_on_rf_frame(&br, frame);
        assert(!br.response_ready);
        if (i == 7) assert(need);
    }
    assert(!br.response_ready);
    cfg_bridge_next_spi_frame(&br, out);
    assert(cfg_frame_parse(out, NULL) == CFG_FRAME_POLL);

    // Response fragments from a different transaction are ignored.
    for (unsigned i = 0; i < 8; ++i) {
        assert(cfg_frame_fragment(CFG_MAGIC_RESPONSE, 0x0b, (uint8_t)i, rsp + i * 8u, frame));
        cfg_bridge_on_rf_frame(&br, frame);
    }
    assert(!br.response_ready);

    // Correct response is accepted out of order and stops request retransmit.
    uint8_t order[8] = {4, 0, 7, 1, 6, 2, 5, 3};
    for (unsigned k = 0; k < 8; ++k) {
        unsigned i = order[k];
        assert(cfg_frame_fragment(CFG_MAGIC_RESPONSE, 0x0a, (uint8_t)i, rsp + i * 8u, frame));
        bool need = cfg_bridge_on_rf_frame(&br, frame);
        assert(!need);
    }
    assert(br.response_ready && br.response_started);
    assert(!memcmp(br.response, rsp, CFG_MESSAGE_SIZE));
    assert(!cfg_bridge_next_rf_request(&br, out));

    // Last response cycles forever until a new request arrives.
    for (unsigned round = 0; round < 3; ++round) {
        for (unsigned i = 0; i < 8; ++i) {
            cfg_bridge_next_spi_frame(&br, out);
            cfg_fragment_t f;
            assert(cfg_frame_parse(out, &f) == CFG_FRAME_RESPONSE);
            assert(f.tid == 0x0a && f.index == i);
            assert(!memcmp(f.data, rsp + i * 8u, 8));
        }
    }

    // A new transaction immediately stops replaying the old response.
    uint8_t req2[CFG_MESSAGE_SIZE];
    put_request(req2, 2, 0x34, 0x90);
    assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 0x0c, 0, req2, frame));
    cfg_bridge_on_spi_frame(&br, frame);
    assert(!br.request_ready && !br.response_ready);
    cfg_bridge_next_spi_frame(&br, out);
    assert(cfg_frame_parse(out, NULL) == CFG_FRAME_POLL);
    for (unsigned i = 1; i < 8; ++i) {
        assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 0x0c, (uint8_t)i, req2 + i * 8u, frame));
        cfg_bridge_on_spi_frame(&br, frame);
    }
    assert(br.request_ready && br.request_tid == 0x0c);
    assert(cfg_bridge_on_rf_frame(&br, poll));
    assert(cfg_bridge_next_rf_request(&br, out));
    cfg_fragment_t nf;
    assert(cfg_frame_parse(out, &nf) == CFG_FRAME_REQUEST);
    assert(nf.tid == 0x0c && nf.index == 0);

    // Zero MOSI frames and broken CRCs are ignored.
    memset(frame, 0, sizeof(frame));
    cfg_bridge_on_spi_frame(&br, frame);
    assert(br.request_ready && br.request_tid == 0x0c);
    assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 0x0d, 0, req, frame));
    frame[11] ^= 1;
    cfg_bridge_on_spi_frame(&br, frame);
    assert(br.request_tid == 0x0c);
}

static void test_end_to_end(void)
{
    cfg_tx_session_t tx;
    cfg_bridge_t br;
    cfg_assembler_t at_rsp;
    uint8_t req[CFG_MESSAGE_SIZE], rsp[CFG_MESSAGE_SIZE];
    uint8_t frame[CFG_FRAME_SIZE];
    put_request(req, 3, 0x41, 0x33);
    put_response(rsp, req, 0xaa);
    cfg_tx_reset(&tx);
    cfg_bridge_reset(&br);
    cfg_assembler_reset(&at_rsp);

    // AT32 pushes its request fragments over the full-duplex SPI polls while
    // the bridge already cycles 0xC0 polls.
    for (unsigned cycle = 0; cycle < 12; ++cycle) {
        uint8_t spi[CFG_FRAME_SIZE];
        cfg_bridge_next_spi_frame(&br, spi);
        if (cfg_frame_parse(spi, NULL) != CFG_FRAME_RESPONSE) {
            unsigned i = cycle % 8u;
            assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 0x55, (uint8_t)i, req + i * 8u, frame));
            cfg_bridge_on_spi_frame(&br, frame);
        }
    }
    assert(br.request_ready && br.request_tid == 0x55);

    unsigned executes = 0, at_done = false, tx_rx_count = 0;
    for (unsigned cycle = 0; cycle < 60 && !at_done; ++cycle) {
        uint8_t tx_frame[CFG_FRAME_SIZE], req_frame[CFG_FRAME_SIZE];
        cfg_tx_next_frame(&tx, tx_frame);
        if (cfg_bridge_on_rf_frame(&br, tx_frame) &&
            cfg_bridge_next_rf_request(&br, req_frame)) {
            uint8_t complete[CFG_MESSAGE_SIZE], tid = 0;
            if (cfg_tx_accept_request(&tx, req_frame, complete, &tid)) {
                assert(tid == 0x55 && !memcmp(complete, req, CFG_MESSAGE_SIZE));
                executes++;
                cfg_tx_respond(&tx, tid, complete, rsp);
            }
            tx_rx_count++;
        }
        // Occasionally inject a duplicate of the last request fragment.
        if ((cycle % 5u) == 0 && br.request_ready && !tx.have_last) {
            uint8_t duplicate[CFG_MESSAGE_SIZE];
            uint8_t tid = 0;
            (void)cfg_tx_accept_request(&tx, req_frame, duplicate, &tid);
        }
        uint8_t spi[CFG_FRAME_SIZE];
        cfg_bridge_next_spi_frame(&br, spi);
        cfg_frame_kind_t kind = cfg_frame_parse(spi, NULL);
        if (kind == CFG_FRAME_RESPONSE) {
            cfg_feed_result_t r = cfg_assembler_feed(&at_rsp, CFG_MAGIC_RESPONSE, spi);
            if (r == CFG_FEED_COMPLETE) {
                assert(at_rsp.tid == 0x55);
                assert(!memcmp(at_rsp.buf, rsp, CFG_MESSAGE_SIZE));
                at_done = true;
            }
        }
    }
    assert(executes == 1 && at_done && tx_rx_count >= 8);

    // Further duplicate request fragments cannot re-execute the cached write.
    for (unsigned i = 0; i < 8; ++i) {
        assert(cfg_frame_fragment(CFG_MAGIC_REQUEST, 0x55, (uint8_t)i, req + i * 8u, frame));
        uint8_t duplicate[CFG_MESSAGE_SIZE], tid = 0;
        assert(!cfg_tx_accept_request(&tx, frame, duplicate, &tid));
    }
    assert(!memcmp(tx.last_request, req, CFG_MESSAGE_SIZE));
}

int main(void)
{
    test_frames();
    test_commands();
    test_assembler();
    test_tx_session();
    test_bridge_session();
    test_end_to_end();
    puts("wireless configuration fragments, dedup, filtering and sessions passed");
    return 0;
}
