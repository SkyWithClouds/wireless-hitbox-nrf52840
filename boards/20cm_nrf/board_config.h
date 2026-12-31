/* 20cm 18-key XInput layout. Bit order matches web/v3/tables.mjs. */
const tx_board_t tx_board={
    .keys={
        P0(29), P1(15), P1(13), P0(31), /* D-pad */
        P0(9), P1(6), P0(20), P1(0),    /* A B X Y */
        P0(22), P0(24), P0(11), P1(4),  /* LB RB LT RT */
        P0(2), P1(11), PIN_NONE, P0(10), /* LS RS unused LY+ */
        PIN_NONE, PIN_NONE,
        P0(6), P0(8), P0(17),            /* Start Back Guide */
        PIN_NONE, PIN_NONE
    },
    .xinput=true, .lf_xtal=false, .pull=INTERNAL_PULLUP, .normal_mask=0x1cbfff,
    .sda_pin=PIN_NONE, .scl_pin=PIN_NONE, .panel=SSD1306, .oled_address=0,
    .rgb_pin=PIN_NONE, .led_count=0, .pixel_bytes=3, .extvcc_en_pin=P0(13),
    .selector=NO_SELECTOR, .mode_ain_pin=PIN_NONE, .lock_pin=PIN_NONE, .special_pin=PIN_NONE,
    .battery=INTERNAL_VDDH, .battery_pin=PIN_NONE
};
