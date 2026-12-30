#ifndef DSP_JOBS_TEST_PROGRAMS_H
#define DSP_JOBS_TEST_PROGRAMS_H

/* Host-format programs, as the build would declare them. */

#include <stdint.h>

#include "fm_dsp_jobs.h"

#define TEST_VADD_WORDS 16
#define TEST_STREAM_BYTES 256u

/* parameter: words; inputs a, b; output a + b, word by word. */
extern const struct FM_DspProgram FM_DspProgram_vadd;
/* vadd whose end step reports an error. */
extern const struct FM_DspProgram FM_DspProgram_vaddError;
/* parameter: bytes; region 0 read, region 1 written with each byte
 * inverted; output: the sum of the bytes read. */
extern const struct FM_DspProgram FM_DspProgram_stream;
/* Writes 0xee over both regions it writes and never ends; a completion
 * still arrives as the provider stops waiting. */
extern const struct FM_DspProgram FM_DspProgram_spin;
/* Writes 0xdd over its region and completes after 50 ms. */
extern const struct FM_DspProgram FM_DspProgram_slow;
/* vadd's declaration with no image for this firmware, with an image only
 * another provider runs, and with inputs larger than the DSP's memory. */
extern const struct FM_DspProgram FM_DspProgram_none;
extern const struct FM_DspProgram FM_DspProgram_foreign;
extern const struct FM_DspProgram FM_DspProgram_oversized;
/* Nine regions it reads. */
extern const struct FM_DspProgram FM_DspProgram_wide;

/* The region addresses the last stream job saw. */
extern uint64_t test_stream_addresses[2];

#endif
