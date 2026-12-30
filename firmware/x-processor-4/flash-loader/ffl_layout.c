/* Compiled wire layout, checked by the Python builder against its struct formats. */
#include "ffl_format.h"

const unsigned ffl_wire_layout[15] = {
	sizeof(struct ffl_header), sizeof(struct ffl_flash_params), sizeof(struct ffl_identity),
	sizeof(struct ffl_word_patch), sizeof(struct ffl_copy), sizeof(struct ffl_zero),
	sizeof(struct ffl_window), sizeof(struct ffl_resident_data),
	FFL_OFFSET(struct ffl_header, reloc_size), FFL_OFFSET(struct ffl_header, stage_main),
	FFL_OFFSET(struct ffl_header, loader_crc32), FFL_OFFSET(struct ffl_header, flash),
	FFL_OFFSET(struct ffl_resident_data, handoff_state),
	FFL_OFFSET(struct ffl_resident_data, set_overlay_off),
	FFL_OFFSET(struct ffl_flash_params, prefix)};
