ENTRY(Reset_Handler)
MEMORY {
 FLASH (rx) : ORIGIN = 0x26000, LENGTH = 0xc3000
 RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 256K
}
__config_a = 0xE9000;
__config_b = 0xEA000;
__network_a = 0xEB000;
__network_b = 0xEC000;
ASSERT(__config_a == 0xE9000 && __config_b == 0xEA000, "config page layout")
ASSERT(__network_a == 0xEB000 && __network_b == 0xEC000, "network page layout")
_estack = ORIGIN(RAM) + LENGTH(RAM);
SECTIONS {
 .vectors : { KEEP(*(.isr_vector)) } > FLASH
 /* File offset 0x100, immediately after the 64 vectors. */
 .tx_identity ORIGIN(FLASH) + 0x100 : {
    LONG(0x54554248) /* HBUT */
    LONG(0x31305658) /* XV01 */
    LONG(LOADADDR(.data) + SIZEOF(.data) - ORIGIN(FLASH))
 } > FLASH
 .text : { *(.text*) *(.rodata*) . = ALIGN(4); } > FLASH
 .ARM.exidx : { *(.ARM.exidx*) } > FLASH
 .data : { . = ALIGN(4); _sdata = .; *(.data*) . = ALIGN(4); _edata = .; } > RAM AT>FLASH
 _sidata = LOADADDR(.data);
 .bss (NOLOAD) : { . = ALIGN(4); _sbss = .; *(.bss*) *(COMMON) . = ALIGN(4); _ebss = .; } > RAM
 PROVIDE(end = _ebss);
 ASSERT(_ebss + 4096 <= _estack, "RAM overflow including 4 KB TX stack")
}
