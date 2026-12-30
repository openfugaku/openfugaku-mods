/*
 * Which SD card the autostart stub starts: its configuration words and its
 * tests of ffinit.bin and ffboot.bin. The stub (sd_autostart.c) and the
 * installer that writes it (decomp/mods/sd-autostart/sd_autostart_card.c)
 * both use this file, so the installer never writes the stub for a card the
 * stub would not start.
 */
#ifndef FM_SD_AUTOSTART_CARD_H
#define FM_SD_AUTOSTART_CARD_H

#define FM_AUTOSTART_MAX_PADS 8u
#define FM_AUTOSTART_INIT_MAX_BYTES 0x100000u
#define FM_AUTOSTART_HEADER_OFFSET 0x100u
#define FM_AUTOSTART_HEADER_MAGIC 0x52444c46u /* 'FLDR' */
#define FM_AUTOSTART_HEADER_VERSION 1u
#define FM_AUTOSTART_HEADER_FILE_SIZE_WORD 3u

/* The block builder fills these words from the firmware's facts. */
struct fm_config {
	unsigned int stack_top;           /* entry code reads the first three words */
	unsigned int stock_address;
	unsigned int ram_dest;            /* where ffboot.bin is loaded and entered; the builder requires 0 */
	unsigned int rom_mount, rom_open, rom_read, rom_close, rom_clear_workspace, rom_pad_a, rom_pad_b;
	unsigned int workspace;           /* file system and file objects, WORKSPACE_BYTES */
	unsigned int crc_table;           /* 256 words */
	unsigned int scratch;             /* receives the ffinit.bin prefix */
	unsigned int prefix_bytes;        /* ffinit.bin bytes read, a multiple of 4 */
	unsigned int config_offset;       /* offset of the ffinit_config words inside ffinit.bin */
	unsigned int max_boot_bytes;
	unsigned int pad_a_count, pad_a[FM_AUTOSTART_MAX_PADS];
	unsigned int pad_b_count, pad_b[FM_AUTOSTART_MAX_PADS];
};

/*
 * The tests are macros so that the stub compiles to the bytes it had before
 * they moved here: installed cameras and the installer know it by its CRC32.
 * config[0] of ffinit.bin's ffinit_config must equal ram_dest; config[1] and
 * config[2] are ffboot.bin's size and CRC32.
 */
#define FM_AUTOSTART_SIZE_REFUSED(size, stub) \
	((size) < FM_AUTOSTART_HEADER_OFFSET + 0x20 || (size) > (stub).max_boot_bytes \
	 || ((size) & 3))
/* `header` points FM_AUTOSTART_HEADER_OFFSET into ffboot.bin. */
#define FM_AUTOSTART_HEADER_REFUSED(header, size) \
	((header)[0] != FM_AUTOSTART_HEADER_MAGIC || (header)[1] != FM_AUTOSTART_HEADER_VERSION \
	 || (header)[FM_AUTOSTART_HEADER_FILE_SIZE_WORD] != (size))

#endif
