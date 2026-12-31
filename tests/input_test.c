#include "input.h"
#include "layers.h"
#include <string.h>
#undef NDEBUG
#include <assert.h>

static tx_board_t make_board(uint32_t normal_mask, bool mapped)
{
    tx_board_t b;
    memset(&b, 0, sizeof(b));
    for (unsigned i = 0; i < KEY_COUNT; ++i) {
        b.keys[i] = PIN_NONE;
        b.layer[i] = UNMAPPED;
    }
    b.normal_mask = normal_mask;
    b.outputs_mapped = mapped;
    return b;
}

static void check_legacy_mapping(void)
{
    tx_board_t b = make_board(0x1ffffu, false);
    layer_state_t s = {.mode = NORMAL};
    assert(map_layer(&s, &b, NORMAL, 1u << 4, 1u << 4, 0).buttons == (1u << 4));
    // Non-extended boards keep the original physical 0..3 SOCD behavior.
    assert(map_layer(&s, &b, NORMAL, 3u, 3u, 0).buttons == 0);
}

static void check_extended_mapping(void)
{
    tx_board_t b = make_board(0x7fffffu, true);
    b.outputs[4] = 1u << 4; // A1
    b.outputs[5] = 1u << 4; // A1 shared by two physical slots
    b.outputs[6] = (1u << 6) | (1u << 7) | (1u << 16); // one slot, several outputs
    b.outputs[7] = 0; // disabled slot
    layer_state_t s = {.mode = NORMAL};
    uint32_t both = (1u << 4) | (1u << 5);
    assert(map_layer(&s, &b, NORMAL, both, both, 0).buttons == (1u << 4));
    // Releasing one shared key keeps the logical output while the other holds.
    assert(map_layer(&s, &b, NORMAL, 1u << 4, 1u << 4, 0).buttons == (1u << 4));
    assert(map_layer(&s, &b, NORMAL, 1u << 5, 1u << 5, 0).buttons == (1u << 4));
    assert(map_layer(&s, &b, NORMAL, 0, 0, 0).buttons == 0);
    uint32_t one = 1u << 6;
    assert(map_layer(&s, &b, NORMAL, one, one, 0).buttons ==
           ((1u << 6) | (1u << 7) | (1u << 16)));
    assert(map_layer(&s, &b, NORMAL, 0, 0, 0).buttons == 0);
    assert(map_layer(&s, &b, NORMAL, 1u << 7, 1u << 7, 0).buttons == 0);
}

static void check_output_socd_and_lock(void)
{
    // Physical slots 0..3 are no longer necessarily directions: pressing
    // physical 0+1 must not pre-cancel before output mapping.
    tx_board_t b = make_board(0x7fffffu, true);
    b.outputs[0] = 1u << 4;
    b.outputs[1] = 1u << 5;
    layer_state_t s = {.mode = NORMAL};
    assert(map_layer(&s, &b, NORMAL, 3u, 3u, 0).buttons == ((1u << 4) | (1u << 5)));

    // SOCD applies to the merged logical directions, regardless of slot.
    b = make_board(0x7fffffu, true);
    b.outputs[0] = 1u << 0; // UP
    b.outputs[1] = 1u << 1; // DOWN
    b.outputs[2] = 1u << 2; // RIGHT
    b.outputs[3] = 1u << 3; // LEFT
    s = (layer_state_t){.mode = NORMAL};
    assert(map_layer(&s, &b, NORMAL, 3u, 3u, 0).buttons == 0);
    assert(map_layer(&s, &b, NORMAL, 0, 0, 0).buttons == 0);
    assert(map_layer(&s, &b, NORMAL, 12u, 12u, 0).buttons == 0);

    // All outputs are merged before cleaning: only the conflicting directions
    // are removed while non-direction outputs from both keys remain.
    b = make_board(0x7fffffu, true);
    b.outputs[4] = (1u << 0) | (1u << 4); // UP + A1
    b.outputs[5] = (1u << 1) | (1u << 5); // DOWN + A2
    s = (layer_state_t){.mode = NORMAL};
    assert(map_layer(&s, &b, NORMAL, 1u << 4, 1u << 4, 0).buttons ==
           ((1u << 0) | (1u << 4)));
    assert(map_layer(&s, &b, NORMAL, (1u << 4) | (1u << 5), (1u << 4) | (1u << 5), 0).buttons ==
           ((1u << 4) | (1u << 5)));
    assert(map_layer(&s, &b, NORMAL, 0, 0, 0).buttons == 0);

    // Tournament lock filters the logical outputs after mapping and SOCD.
    b = make_board(0x7fffffu, true);
    b.outputs[6] = (1u << 0) | (1u << 1) | (1u << 4) | (1u << 17) | (1u << 18) | (1u << 22);
    s = (layer_state_t){.mode = LOCKED};
    assert(map_layer(&s, &b, LOCKED, 1u << 6, 1u << 6, 0).buttons ==
           ((1u << 4) | (1u << 17)));
    s = (layer_state_t){.mode = NORMAL};
    assert(map_layer(&s, &b, NORMAL, 1u << 6, 1u << 6, 0).buttons ==
           ((1u << 4) | (1u << 17) | (1u << 18) | (1u << 22)));
}

static void check_mode_switch_suppression(void)
{
    tx_board_t b = make_board(0x7fffffu, true);
    b.outputs[4] = 1u << 4;
    b.layer[4] = OPTIONS;
    layer_state_t s = {.mode = NORMAL};
    uint32_t held = 1u << 4;
    assert(map_layer(&s, &b, NORMAL, held, held, 0).buttons == held);
    layer_output_t o = map_layer(&s, &b, SPECIAL, held, held, 0);
    assert(o.changed && !o.buttons && !o.local);
    o = map_layer(&s, &b, SPECIAL, held, held, 0);
    assert(!o.buttons && !o.local); // held across the switch stays suppressed
    map_layer(&s, &b, SPECIAL, 0, 0, 0);
    o = map_layer(&s, &b, SPECIAL, held, held, 0);
    // Special layer keeps its functional binding and ignores normal outputs.
    assert(o.buttons == (1u << 18) && !o.local);
    map_layer(&s, &b, SPECIAL, 0, 0, 0);
    o = map_layer(&s, &b, NORMAL, held, held, 0);
    assert(o.changed && !o.buttons);
    assert(!map_layer(&s, &b, NORMAL, held, held, 0).buttons);
    map_layer(&s, &b, NORMAL, 0, 0, 0);
    assert(map_layer(&s, &b, NORMAL, held, held, 0).buttons == held);
}

int main(void)
{
    hb_keys_t k = {0};
    assert(hb_sample(&k, 1, UINT32_MAX - 100) == 1);
    assert(hb_sample(&k, 2, 50) == 3 && hb_clean(3, false) == 0);
    assert(hb_sample(&k, 2, 5000) == 2);
    assert(hb_clean(0x4000f, true) == 0 && hb_clean(0x40001, false) == 0x40001);
    check_legacy_mapping();
    check_extended_mapping();
    check_output_socd_and_lock();
    check_mode_switch_suppression();
    return 0;
}
