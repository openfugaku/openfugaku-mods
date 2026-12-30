/* Pure flash-loader interpreter: no MMIO, coprocessor or assembly; all access goes through ffl_hw.h. */
#ifndef FFL_CORE_H
#define FFL_CORE_H
#include "ffl_format.h"
#include "ffl_hw.h"

enum {
	FFL_OK = 0,
	FFL_E_FLASH_SAMPLE = 1,
	FFL_E_IDENTITY = 2,
	FFL_E_LOADER_CRC = 3,
	FFL_E_LOADER_WORD = 4,
	FFL_E_WINDOW = 5,
	FFL_E_STATE = 6
};

struct ffl_patch_result { u32 applied, already, mismatch, first_bad_index; };

void ffl_crc32_table(u32 table[256]);
/* zlib-compatible running CRC32 over aperture words; crc_in is 0 for a new CRC. */
u32 ffl_crc32_flash(const u32 table[256], u32 address, u32 bytes, u32 crc_in);
int ffl_flash_initialize(const struct ffl_flash_params *params);
/* The same sample scan, against `entry`'s CRC32 instead of the training prefix; after a failed
 * ffl_flash_initialize, which has already set the controller up. */
int ffl_flash_calibrate_identity(const struct ffl_flash_params *params, const u32 table[256],
                                 const struct ffl_identity *entry);
int ffl_flash_identity(const struct ffl_flash_params *params, const u32 table[256],
                       const struct ffl_identity *entries, u32 count, u32 *failed_id);
int ffl_loader_copy(const struct ffl_header *header, const u32 table[256]);
struct ffl_patch_result ffl_apply_words(const struct ffl_word_patch *patches, u32 count);
int ffl_install_regions(const struct ffl_header *header);
int ffl_check_header(const struct ffl_header *header);
/* Typed table accessors; each assumes ffl_check_header accepted the header. */
const struct ffl_identity *ffl_header_identity(const struct ffl_header *header);
const struct ffl_word_patch *ffl_header_loader_patches(const struct ffl_header *header);
const struct ffl_window *ffl_header_windows(const struct ffl_header *header);
const struct ffl_copy *ffl_header_copies(const struct ffl_header *header);
const struct ffl_zero *ffl_header_zeros(const struct ffl_header *header);

#endif
