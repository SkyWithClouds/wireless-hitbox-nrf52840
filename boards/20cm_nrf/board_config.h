/* Included only by the TX configuration translation unit.
 * 20cm-无线nrf (v2.0): 16 Kailh Choc/MX sockets + 3 top-right FN switches,
 * SuperMini nRF52840, no OLED, no RGB, no mode selector, internal pull-ups. */
const tx_board_t tx_board={
    .keys={
        P1(11), P1(15), P1(13), P0(31), /* bit 0..3:  U(U5), D(U4), L(U2), R(U3) */
        P1(1),  P1(0),  P0(24), P0(22), /* bit 4..7:  LP(U11), MP(U10), HP(U9), L1(U8) */
        P0(9),  P1(6),  P1(4),  P0(11), /* bit 8..11: LK(U15/NFC1), MK(U14), HK(U13), L2(U12) */
        P0(2),  P0(29), P0(20), P0(10), /* bit 12..15: P1(U7), P2(U1), P3(U17), P4(U16/NFC2) */
        PIN_NONE, PIN_NONE,             /* bit 16..17: unused A13/A14 */
        P0(6),  P0(8),  P0(17),         /* bit 18..20: F1/Start(SW3), F2/Select(SW1), F3/Home(SW2) */
        PIN_NONE, PIN_NONE              /* bit 21..22: unused F4/F5 */
    },
    .lf_xtal=false, .pull=INTERNAL_PULLUP, .normal_mask=0x1cffff,
    .sda_pin=PIN_NONE, .scl_pin=PIN_NONE, .panel=SSD1306, .oled_address=0,
    .rgb_pin=PIN_NONE, .led_count=0, .pixel_bytes=3, .extvcc_en_pin=P0(13),
    .selector=NO_SELECTOR, .mode_ain_pin=PIN_NONE, .lock_pin=PIN_NONE, .special_pin=PIN_NONE,
    .battery=INTERNAL_VDDH, .battery_pin=PIN_NONE
};
