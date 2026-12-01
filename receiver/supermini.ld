ENTRY(Reset_Handler)
MEMORY {
 FLASH (rx) : ORIGIN = 0x26000, LENGTH = 0xc5000
 RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 256K
}
__network_a = ORIGIN(FLASH) + LENGTH(FLASH);
__network_b = __network_a + 0x1000;
ASSERT(__network_a == 0xeb000 && __network_b == 0xec000, "network page layout")
_estack = ORIGIN(RAM) + LENGTH(RAM);
SECTIONS {
 .vectors : { KEEP(*(.isr_vector)) } > FLASH
 .text : { *(.text*) *(.rodata*) . = ALIGN(4); } > FLASH
 .ARM.exidx : { *(.ARM.exidx*) } > FLASH
 .data : { . = ALIGN(4); _sdata = .; *(.data*) . = ALIGN(4); _edata = .; } > RAM AT>FLASH
 _sidata = LOADADDR(.data);
 .bss (NOLOAD) : { . = ALIGN(4); _sbss = .; *(.bss*) *(COMMON) . = ALIGN(4); _ebss = .; } > RAM
 PROVIDE(end = _ebss);
 ASSERT(_ebss + 2048 <= _estack, "RAM overflow including stack")
}
