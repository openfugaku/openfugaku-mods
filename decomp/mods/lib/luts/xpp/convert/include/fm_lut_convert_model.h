#ifndef FM_LUT_CONVERT_MODEL_H
#define FM_LUT_CONVERT_MODEL_H

#include <stddef.h>

#include "fm_lut_convert_tables.h"

enum FM_LutConvertResult {
    FM_LUT_CONVERT_WORK,
    FM_LUT_CONVERT_READ,
    FM_LUT_CONVERT_DONE,
    FM_LUT_CONVERT_CANCELLED,
    FM_LUT_CONVERT_1D,
    FM_LUT_CONVERT_DOMAIN,
    FM_LUT_CONVERT_SIZE,
    FM_LUT_CONVERT_DATA,
    FM_LUT_CONVERT_FIT_ERROR,
};

struct FM_LutConvertModel;

enum FM_LutModelPart {
    FM_LUT_MODEL_STATE,
    FM_LUT_MODEL_INPUT,
    FM_LUT_MODEL_SAMPLES,
    FM_LUT_MODEL_SCRATCH,
    FM_LUT_MODEL_PARTS,
};
size_t FM_LutConvertModel_partSize(enum FM_LutModelPart);
struct FM_LutConvertModel *FM_LutConvertModel_beginParts(void *const parts[FM_LUT_MODEL_PARTS],
                                                         const struct FM_LutConvertTables *tables,
                                                         unsigned input, const char *stem);

enum { FM_LUT_MODEL_HEADER_BYTES = 16, FM_LUT_MODEL_READ_BYTES = 16384 };
enum {
    FM_LUT_MODEL_LIVE_HEADER_BYTES = FM_LUT_MODEL_HEADER_BYTES + 188,
    FM_LUT_MODEL_LIVE_BYTES = FM_LUT_MODEL_LIVE_HEADER_BYTES + 4913 * 4,
};

struct FM_LutConvertFiles {
    const char *recipe;
    unsigned recipe_bytes;
    const void *companion_header, *companion_nodes;
    unsigned companion_bytes;
    unsigned candidate;
    float p95, p99;
    const void *live_header, *live_nodes;
};

size_t FM_LutConvertModel_size(void);
/* input is enum lut_input. Storage must be aligned for double. The tables stay
 * readable until the last step. */
struct FM_LutConvertModel *FM_LutConvertModel_begin(void *storage, const struct FM_LutConvertTables *tables,
                                                    unsigned input, const char *stem);
/* Performs one bounded unit of work. READ asks the caller to supply bytes
 * from readOffset(). Each pass starts at offset zero. */
enum FM_LutConvertResult FM_LutConvertModel_step(struct FM_LutConvertModel *);
unsigned FM_LutConvertModel_readOffset(const struct FM_LutConvertModel *);
/* Keep the supplied range alive until the next READ or terminal result. */
void FM_LutConvertModel_feed(struct FM_LutConvertModel *, const char *data,
                             unsigned bytes, int eof);
void FM_LutConvertModel_cancel(struct FM_LutConvertModel *);
unsigned FM_LutConvertModel_percent(const struct FM_LutConvertModel *);
struct FM_LutConvertFiles FM_LutConvertModel_files(const struct FM_LutConvertModel *, unsigned base);

#endif
