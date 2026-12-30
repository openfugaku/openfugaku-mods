/* Stock starts a development with one of two calls of record_process_image,
 * chosen by a byte of the picture's parameters. Both calls pass the same
 * descriptors: the input holds the RAF's samples as the file does, below
 * TOP_ROWS rows of padding, and the output is a buffer of the same size that
 * the camera only writes. */
#include "x70mod.h"
#include "fm_caches.h"
#include "fm_camera_state.h"
#include "fm_log.h"
#include "fm_memory_map.h"
#include "../include/fm_raw_conversion_samples.h"

struct Descriptor {
    uint32_t word0, address, bytes, stride, row_bytes, rows, flags;
};

/* The 24-megapixel X-Trans sensor of this processor generation. */
enum {
    MODE_RAW_INPUT = 5, TOP_ROWS = 24, ROWS = 4056, FILE_ROWS = 4032, STRIDE = 12320, ROW_BYTES = 12064,
    OUTPUT_FLAGS = 0x10000,
};

extern const char raw_conversion_input_direct_call[], raw_conversion_input_two_stage_call[];
extern int record_process_image(unsigned int record, const unsigned char *mode, const struct Descriptor *input,
                                const struct Descriptor *output, unsigned int description, unsigned int parameters);
extern int dispatch_delay_request(int milliseconds);
extern const char playback_selected_path[];

static FM_RawConversionSamplesHandler current;

void FM_RawConversionSamples_setHandler(FM_RawConversionSamplesHandler handler)
{
    current = handler;
}

void FM_RawConversionSamples_wait(unsigned int milliseconds)
{
    (void)dispatch_delay_request((int)milliseconds);
}

/* The input's and output's buffers while the handler runs. Stock lays them
 * out, so their edge lines can hold other bytes. */
static const struct Descriptor *syncInput, *syncOutput;

static void syncBuffer(const struct Descriptor *buffer)
{
    if (buffer)
        (void)FM_Caches_transferEnclosing((const void *)buffer->address, buffer->bytes,
                                          FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_MAY_WALK);
}

void FM_RawConversionSamples_sync(void)
{
    syncBuffer(syncInput);
    syncBuffer(syncOutput);
}

const char *FM_RawConversionSamples_selectedPath(void)
{
    return playback_selected_path;
}

/* One bit for each field that is not what this code knows; 0 to go on. */
static unsigned int unknownShape(const unsigned char *mode, const struct Descriptor *in, const struct Descriptor *out)
{
    if (!mode || !in || !out) return 1;
    return (unsigned int)(mode[0] != MODE_RAW_INPUT) << 1 | (unsigned int)(mode[2] != TOP_ROWS) << 2 |
           (unsigned int)(in->stride != STRIDE) << 3 | (unsigned int)(in->row_bytes != ROW_BYTES) << 4 |
           (unsigned int)(in->rows != ROWS) << 5 | (unsigned int)(in->flags != 0) << 6 |
           (unsigned int)(out->stride != STRIDE) << 7 | (unsigned int)(out->flags != OUTPUT_FLAGS) << 8 |
           (unsigned int)(out->bytes < ROWS * STRIDE) << 9 | (unsigned int)(in->bytes < ROWS * STRIDE) << 10 |
           (unsigned int)((in->address & 63u) != 0) << 11 | (unsigned int)((out->address & 63u) != 0) << 12;
}

static int writable(uint32_t address, uint32_t bytes)
{
    while (bytes) {
        struct FM_MemoryMapRun run;
        if (!FM_MemoryMap_describe((const void *)address, bytes, &run) || !run.mapped || !run.normal ||
            !run.readable || !run.writable || run.physical != address)
            return 0;
        address += run.bytes;
        bytes -= run.bytes;
    }
    return 1;
}

static int develop(unsigned int record, const unsigned char *mode, const struct Descriptor *input,
                   const struct Descriptor *output, unsigned int description, unsigned int parameters)
{
    const FM_RawConversionSamplesHandler handler = current;
    if (handler && FM_CameraState_mode() != FM_CAMERA_STATE_REC) {
        const unsigned int unknown = unknownShape(mode, input, output);
        if (unknown) {
            FM_LOG_TEXT("raw samples: unknown shape", unknown);
        } else if (!writable(input->address, input->bytes) || !writable(output->address, output->bytes)) {
            FM_LOG_TEXT("raw samples: not mapped", input->address);
        } else {
            const struct FM_RawConversionSamples samples = {
                .samples = (uint16_t *)(input->address + TOP_ROWS * STRIDE),
                .stride = STRIDE / 2, .width = ROW_BYTES / 2, .height = FILE_ROWS,
                .scratch = (uint8_t *)output->address, .scratch_bytes = output->bytes,
            };
            syncInput = input;
            syncOutput = output;
            handler(&samples);
            syncInput = syncOutput = 0;
        }
    }
    return record_process_image(record, mode, input, output, description, parameters);
}
FM_HOOK_BL(raw_conversion_input_direct_call, develop);
FM_HOOK_BL(raw_conversion_input_two_stage_call, develop);
