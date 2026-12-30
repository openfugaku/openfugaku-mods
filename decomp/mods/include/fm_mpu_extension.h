/* Safe extension image ABI for the X70 User-mode MPU runtime.
 *
 * A safe extension is a relocatable image with a constant exports table.
 * The resident caller supplies an executable image aperture, a read-only
 * input aperture, and a writable output aperture. The output aperture also
 * holds the call header and the guest's private stack. No resident code,
 * stock data, device register or loader state is mapped into User mode.
 */
#ifndef FM_MPU_EXTENSION_H
#define FM_MPU_EXTENSION_H

#include <stdint.h>

#define FM_MPU_EXTENSION_MAGIC 0x55504d46u  /* "FMPU" */
#define FM_MPU_EXTENSION_VERSION 1u

/* The guest stack grows down from the top of the output aperture. */
#define FM_MPU_EXTENSION_STACK_BYTES 4096u

struct FmMpuExtensionArgs {
    uint32_t input, input_bytes;
    uint32_t output, output_bytes;
    uint32_t config, config_bytes;
    uint32_t mode, flags;
};

#define FM_MPU_EXTENSION_ARGS_BYTES ((uint32_t)sizeof(struct FmMpuExtensionArgs))

struct FmMpuExtensionExports {
    uint32_t magic, version;
    int (*run)(const struct FmMpuExtensionArgs *args);
};

/* Negative values are shared with the gate's exception return codes. */
enum FmMpuExtensionStatus {
    FM_MPU_EXTENSION_OK = 0,
    FM_MPU_EXTENSION_DATA_ABORT = -1,
    FM_MPU_EXTENSION_PREFETCH_ABORT = -2,
    FM_MPU_EXTENSION_BAD_ARGUMENT = -3,
    FM_MPU_EXTENSION_DEADLINE = -4,
    FM_MPU_EXTENSION_BAD_MAP = -5,
    FM_MPU_EXTENSION_UNDEFINED = -6,
    FM_MPU_EXTENSION_BAD_VECTORS = -7,
};

#endif
