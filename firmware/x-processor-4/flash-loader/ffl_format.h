/*
 * Wire formats of the XP4 flash-loader stage and its resident hooks.
 *
 * All fields are little-endian u32 and every table is 4-aligned. Offsets in
 * the header are measured from the start of the header, so they stay valid
 * after the stage relocates its image. No camera constants live here: every
 * address, value and extent arrives through the header and its tables.
 */
#ifndef FFL_FORMAT_H
#define FFL_FORMAT_H

typedef unsigned int u32;
typedef unsigned char u8;

#define FFL_HEADER_MAGIC 0x52444c46u /* 'FLDR' */
#define FFL_HEADER_VERSION 1u
#define FFL_RESIDENT_MAGIC 0x53524c46u /* 'FLRS' */
#define FFL_RESIDENT_VERSION 1u

#define FFL_FLAG_APPLY_MODS 1u
#define FFL_FLAG_LED 2u
/* When the sample scan finds no training prefix (block 0's first 16 bytes), scan again against the
 * CRC32 of identity entry 0: the rescue SD card's, whose block 0 may be erased. */
#define FFL_FLAG_CALIBRATE_ON_IDENTITY 4u

/* The relocated stage image (header, code, tables) is at most this large. */
#define FFL_MAX_RELOC_SIZE 0x7f00u
#define FFL_STAGE_WINDOW 0x10000u
#define FFL_MAX_IDENTITY 64u
#define FFL_MAX_RECORDS 256u
#define FFL_MAX_LOADER_PATCHES 16u
#define FFL_MAX_WINDOWS 16u
#define FFL_MAX_IDENTITY_BYTES 0x20000u

enum { FFL_WINDOW_LOADER_RAM = 0, FFL_WINDOW_DATA_REGION = 1, FFL_WINDOW_CODE_REGION = 2 };

struct ffl_flash_params {
	u32 window, window_size;
	u32 control_reg, control_clear, control_add, control_set, control_clear2;
	u32 pad_reg, pad_value;
	u32 clock_reg, mode_reg, sample_reg;
	u32 scan_clock, scan_mode, final_clock, final_mode;
	u32 sample_base, sample_shift, sample_count;
	u32 prefix[4];
	u32 control_set_final;
	u32 reserved[8];
};

struct ffl_header {
	u32 magic, version, flags;
	u32 file_size, payload_base;
	u32 reloc_size, run_address, stage_main, stack_top;
	u32 identity_off, identity_count;
	u32 loader_dest, loader_flash_off, loader_size, loader_crc32;
	u32 loader_patch_off, loader_patch_count;
	u32 window_off, window_count;
	u32 copy_off, copy_count;
	u32 zero_off, zero_count;
	u32 led_register, led_on, led_off, led_half_period;
	u32 resident_code, resident_data;
	u32 reserved[3];
	struct ffl_flash_params flash;
};

struct ffl_identity { u32 flash_off, length, crc32, id; };
struct ffl_word_patch { u32 address, expected, replacement; };
struct ffl_copy { u32 dest, src_file_offset, length; };
struct ffl_zero { u32 dest, length; };
struct ffl_window { u32 low, high, kind; };

/* Status word bits of ffl_resident_data.status. */
enum {
	FFL_STATUS_HANDOFF_TIMEOUT = 1u << 0,
	FFL_STATUS_HANDOFF_MISMATCH = 1u << 1,
	FFL_STATUS_UNIT6_MISMATCH = 1u << 2,
	FFL_STATUS_OVERLAY_MISMATCH = 1u << 3,
	FFL_STATUS_OVERLAY_INCOMPLETE_AT_FINAL = 1u << 4
};

struct ffl_resident_data {
	u32 magic, version;
	volatile u32 handoff_state; /* 0 idle, 1 applying, 2 done */
	volatile u32 status;
	u32 handoff_core_mask, handoff_applied, handoff_mismatch;
	u32 unit6_calls, unit6_applied, unit6_mismatch;
	u32 overlay_calls, overlay_applied, overlay_mismatch, overlay_cursor, overlay_high_water;
	u32 spin_limit, stock_unit6_load, stock_overlay_callback, overlay_base, overlay_total;
	u32 set_handoff_off, set_handoff_count, set_unit6_off, set_unit6_count, set_overlay_off, set_overlay_count;
	volatile u32 handoff_calls[4];
	u32 overlay_pending; /* overlay words neither applied nor verified yet */
	u32 reserved;
};

#define FFL_STATIC_ASSERT(name, condition) typedef char ffl_assert_##name[(condition) ? 1 : -1]
#define FFL_OFFSET(type, field) ((u32)__builtin_offsetof(type, field))

FFL_STATIC_ASSERT(size_flash_params, sizeof(struct ffl_flash_params) == 0x80);
FFL_STATIC_ASSERT(size_header, sizeof(struct ffl_header) == 0x100);
FFL_STATIC_ASSERT(size_identity, sizeof(struct ffl_identity) == 16);
FFL_STATIC_ASSERT(size_word_patch, sizeof(struct ffl_word_patch) == 12);
FFL_STATIC_ASSERT(size_copy, sizeof(struct ffl_copy) == 12);
FFL_STATIC_ASSERT(size_zero, sizeof(struct ffl_zero) == 8);
FFL_STATIC_ASSERT(size_window, sizeof(struct ffl_window) == 12);
FFL_STATIC_ASSERT(size_resident, sizeof(struct ffl_resident_data) == 0x80);
FFL_STATIC_ASSERT(off_flash, FFL_OFFSET(struct ffl_header, flash) == 0x80);
FFL_STATIC_ASSERT(off_reloc, FFL_OFFSET(struct ffl_header, reloc_size) == 0x14);
FFL_STATIC_ASSERT(off_run, FFL_OFFSET(struct ffl_header, run_address) == 0x18);
FFL_STATIC_ASSERT(off_stage_main, FFL_OFFSET(struct ffl_header, stage_main) == 0x1c);
FFL_STATIC_ASSERT(off_stack, FFL_OFFSET(struct ffl_header, stack_top) == 0x20);
FFL_STATIC_ASSERT(off_identity, FFL_OFFSET(struct ffl_header, identity_off) == 0x24);
FFL_STATIC_ASSERT(off_loader_dest, FFL_OFFSET(struct ffl_header, loader_dest) == 0x2c);
FFL_STATIC_ASSERT(off_loader_crc, FFL_OFFSET(struct ffl_header, loader_crc32) == 0x38);
FFL_STATIC_ASSERT(off_patch, FFL_OFFSET(struct ffl_header, loader_patch_off) == 0x3c);
FFL_STATIC_ASSERT(off_window, FFL_OFFSET(struct ffl_header, window_off) == 0x44);
FFL_STATIC_ASSERT(off_copy, FFL_OFFSET(struct ffl_header, copy_off) == 0x4c);
FFL_STATIC_ASSERT(off_zero, FFL_OFFSET(struct ffl_header, zero_off) == 0x54);
FFL_STATIC_ASSERT(off_led, FFL_OFFSET(struct ffl_header, led_register) == 0x5c);
FFL_STATIC_ASSERT(off_resident, FFL_OFFSET(struct ffl_header, resident_code) == 0x6c);
FFL_STATIC_ASSERT(off_flash_prefix, FFL_OFFSET(struct ffl_flash_params, prefix) == 0x4c);
FFL_STATIC_ASSERT(off_flash_final, FFL_OFFSET(struct ffl_flash_params, control_set_final) == 0x5c);
FFL_STATIC_ASSERT(off_state, FFL_OFFSET(struct ffl_resident_data, handoff_state) == 0x08);
FFL_STATIC_ASSERT(off_unit6, FFL_OFFSET(struct ffl_resident_data, stock_unit6_load) == 0x40);
FFL_STATIC_ASSERT(off_overlay_cb, FFL_OFFSET(struct ffl_resident_data, stock_overlay_callback) == 0x44);
FFL_STATIC_ASSERT(off_set_overlay, FFL_OFFSET(struct ffl_resident_data, set_overlay_off) == 0x60);
FFL_STATIC_ASSERT(off_calls, FFL_OFFSET(struct ffl_resident_data, handoff_calls) == 0x68);
FFL_STATIC_ASSERT(off_pending, FFL_OFFSET(struct ffl_resident_data, overlay_pending) == 0x78);

#endif
