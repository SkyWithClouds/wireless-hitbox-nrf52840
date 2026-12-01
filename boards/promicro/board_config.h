/* Included only by the TX configuration translation unit.
 * Unused inputs must be explicit PIN_NONE. Physical availability still
 * depends on the package, carrier and reset fuses of the selected SoC. */
const tx_board_t tx_board={
    .keys={P0(6),P0(8),P0(17),P0(20),P0(22),P0(24),P1(0),P0(11),
           P1(4),P1(6),P0(9),P0(10),P1(11),P1(13),P1(15),P0(2),P0(29),
           PIN_NONE,PIN_NONE,PIN_NONE,PIN_NONE,PIN_NONE,PIN_NONE},
    .lf_xtal=true, .pull=INTERNAL_PULLUP, .normal_mask=0x1ffff,
    .sda_pin=P1(2), .scl_pin=P1(7), .panel=SSD1306, .oled_address=0x3c,
    .rgb_pin=P1(1), .led_count=4, .pixel_bytes=3, .extvcc_en_pin=P0(13),
    .selector=ANALOG_SELECTOR, .mode_ain_pin=P0(31), .lock_pin=PIN_NONE, .special_pin=PIN_NONE,
    .normal_max=200,.special_min=300,.special_max=1150,.lock_min=1350,.valid_max=3100,
    .battery=INTERNAL_VDDH,.battery_pin=PIN_NONE,
    .layer={[4]=OPTIONS,[5]=SHARE,[6]=HOME,[7]=TOUCHPAD,[8]=CAPTURE,
            [9]=PAIR,[10]=RGB_TOGGLE,[11]=OLED_TOGGLE}
};
