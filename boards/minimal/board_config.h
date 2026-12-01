/* Example carrier: all 23 positions can be routed independently, including
 * normally unused function bits. No rail, display, pixels, NFC pins or LFXO.
 * EXTERNAL_PULLUP assumes physical pullups on each fitted switch. */
const tx_board_t tx_board={
    .keys={P0(0),P0(1),PIN_NONE,P0(3),PIN_NONE,PIN_NONE,PIN_NONE,PIN_NONE,
           PIN_NONE,PIN_NONE,PIN_NONE,PIN_NONE,PIN_NONE,PIN_NONE,PIN_NONE,PIN_NONE,
           PIN_NONE,P1(0),PIN_NONE,P1(1),PIN_NONE,P1(3),P1(15)},
    .pull=EXTERNAL_PULLUP,.normal_mask=0x7fffff,
    .sda_pin=PIN_NONE,.scl_pin=PIN_NONE,.rgb_pin=PIN_NONE,.extvcc_en_pin=PIN_NONE,
    .selector=GPIO_SELECTOR,.mode_ain_pin=PIN_NONE,.lock_pin=P1(9),.special_pin=P1(10),
    .battery=EXTERNAL_AIN,.battery_pin=P0(28),.divider_num=2,.divider_den=1,
    .layer={[0]=CAPTURE,[3]=PAIR,[22]=OPTIONS}
};
