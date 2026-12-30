ENTRY(fm_autostart_entry)
SECTIONS {
    . = fm_flash_address;
    .text : { KEEP(*(.entry)) *(.text*) *(.rodata*) . = ALIGN(4); }
    .data : { *(.data*) *(.bss*) *(COMMON) }
    /DISCARD/ : { *(.note*) *(.comment) *(.ARM.attributes) }
    ASSERT(SIZEOF(.text) <= fm_max_size, "SD autostart exceeds one subsector")
    ASSERT(fm_payload_crc_end - fm_payload_crc_start <= 512,
           "Autostart CRC routine exceeds the reusable sector buffer")
    ASSERT(SIZEOF(.data) == 0, "SD autostart must have no writable flash data")
}
