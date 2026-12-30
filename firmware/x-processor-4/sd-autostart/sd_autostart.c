/*
 * SD autostart: load and verify a flash-loader card's ffboot.bin, or return
 * nonzero and leave the caller to boot stock.
 *
 * The routine repeats what the boot ROM does before it runs a card's FFINIT
 * (clear its workspace, enable the SD pads) and what FFINIT does after: mount,
 * read ffboot.bin to RAM 0 and compare its size and CRC32 with the values the
 * card builder stored in ffinit.bin. Every address arrives through
 * fm_config, which the block builder fills from the firmware's facts.
 *
 * Nothing here may run with unaligned access, the MMU or caches on.
 */
#include "sd_autostart_card.h"

typedef unsigned int u32;
typedef unsigned char u8;

#define MAX_PADS FM_AUTOSTART_MAX_PADS
#define FS_SIZE 0x240u        /* FFINIT: file object at workspace + 0x240 */
#define FILE_SIZE_LOW 4u      /* word index of the file size in the file object */
#define FILE_SIZE_HIGH 5u
#define FILE_WORDS 0x14u      /* FFINIT: read count at workspace + 0x290, after the file object */
#define WORKSPACE_BYTES (FS_SIZE + FILE_WORDS * 4 + 4)
#define CRC_POLY 0xedb88320u

const volatile struct fm_config fm_config __attribute__((section(".fm_config"), used)) = {0};

typedef int (*mount_fn)(void *fs, const char *device, u32 flag);
typedef int (*open_fn)(void *file, const char *name, u32 flag);
typedef int (*read_fn)(void *file, void *dest, u32 size, u32 *actual);
typedef int (*close_fn)(void *file);
typedef void (*pad_fn)(u32 pad);
typedef void (*clear_fn)(void);

static const char device_name[] = "SD40_0";
static const char init_name[] = "ffinit.bin";
static const char boot_name[] = "ffboot.bin";

static void zero_words(u32 address, u32 bytes)
{
	volatile u32 *word = (volatile u32 *)address;
	for (u32 count = bytes / 4; count; count--)
		*word++ = 0;
}

static u32 crc32(u32 address, u32 length, const u32 *table)
{
	const volatile u8 *byte = (const volatile u8 *)address;
	u32 crc = 0xffffffffu;
	while (length--)
		crc = table[(crc ^ *byte++) & 0xff] ^ (crc >> 8);
	return ~crc;
}

static void crc_table_init(u32 *table)
{
	for (u32 index = 0; index < 256; index++) {
		u32 value = index;
		for (u32 bit = 0; bit < 8; bit++)
			value = (value >> 1) ^ ((value & 1) ? CRC_POLY : 0);
		table[index] = value;
	}
}

/*
 * Opens `name`, requires a size within [minimum, maximum] below 4 GiB and reads `want` bytes.
 * An opened file is closed on every path; a file that did not open is never closed.
 */
static int read_file(u32 *file, const char *name, u32 minimum, u32 maximum, u32 want, u32 dest,
		     u32 *actual, u32 *written)
{
	int status = 0;
	u32 size;
	zero_words((u32)file, FILE_WORDS * 4);
	if (((open_fn)fm_config.rom_open)(file, name, 1))
		return -1;
	size = file[FILE_SIZE_LOW];
	if (file[FILE_SIZE_HIGH] || size < minimum || size > maximum || want > size) {
		status = -2;
	} else {
		*actual = 0;
		if (written)
			*written = want;
		if (((read_fn)fm_config.rom_read)(file, (void *)dest, want, actual) || *actual != want)
			status = -3;
	}
	((close_fn)fm_config.rom_close)(file);
	return status;
}

int fm_autostart_main(void)
{
	const u32 dest = fm_config.ram_dest;
	u32 *fs = (u32 *)fm_config.workspace;
	u32 *file = fs + FS_SIZE / 4;
	u32 *actual = file + FILE_WORDS;
	u32 *table = (u32 *)fm_config.crc_table;
	u32 prefix = fm_config.scratch;
	u32 expected_size, expected_crc, written = 0;
	int status = -1;

	/* The ROM's SD boot prologue. */
	((clear_fn)fm_config.rom_clear_workspace)();
	for (u32 index = 0; index < fm_config.pad_a_count && index < MAX_PADS; index++)
		((pad_fn)fm_config.rom_pad_a)(fm_config.pad_a[index]);
	for (u32 index = 0; index < fm_config.pad_b_count && index < MAX_PADS; index++)
		((pad_fn)fm_config.rom_pad_b)(fm_config.pad_b[index]);
	zero_words((u32)fs, WORKSPACE_BYTES);

	if (((mount_fn)fm_config.rom_mount)(fs, device_name, 1))
		return -1;

	/* ffinit.bin carries the length and CRC32 of the ffboot.bin built with it. */
	status = read_file(file, init_name, fm_config.prefix_bytes, FM_AUTOSTART_INIT_MAX_BYTES,
			   fm_config.prefix_bytes, prefix, actual, 0);
	if (status)
		return status;
	{
		const u32 *config = (const u32 *)(prefix + fm_config.config_offset);
		expected_size = config[1];
		expected_crc = config[2];
		if (config[0] != dest)
			return -4;
	}
	if (FM_AUTOSTART_SIZE_REFUSED(expected_size, fm_config))
		return -5;

	/* An opened ffboot.bin may overwrite RAM; any failure after that clears what was written. */
	status = read_file(file, boot_name, expected_size, expected_size, expected_size, dest, actual, &written);
	if (status == 0) {
		const volatile u32 *header = (const volatile u32 *)(dest + FM_AUTOSTART_HEADER_OFFSET);
		crc_table_init(table);
		if (crc32(dest, expected_size, table) != expected_crc)
			status = -7;
		else if (FM_AUTOSTART_HEADER_REFUSED(header, expected_size))
			status = -8;
	}
	if (status && written)
		zero_words(dest, written);
	return status;
}
