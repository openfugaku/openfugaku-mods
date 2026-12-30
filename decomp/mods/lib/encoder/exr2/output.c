/* Primary JPEG output stays in the stock per-frame, contiguous-slot arena. */
#include "api.h"
#include "x70mod.h"
#include "media/metadata.h"
#include "capture/frame/background_frame.h"
#include "../include/fm_jpeg_output.h"
#include "../include/fm_jpeg_scale.h"
#include "../include/jpeg_output_capacity.h"

/* Whole-file ceiling for the EXR II main output arena. */
#define JPEG_OUTPUT_MAX_BYTES 33786368u

unsigned int jpeg_output_allocation(struct background_context *context,
                                    unsigned int operation, int variant)
{
    unsigned int bytes = record_background_operation_memory_size(context, operation, variant);
    /* 10/11 are the main output records; 12 is the secondary/preview record. */
    if (operation == 0x22 && (variant == 10 || variant == 11))
        return FM_StillJpeg_demanded(bytes, JPEG_OUTPUT_MAX_BYTES);
    return bytes;
}
FM_HOOK_CALL(record_background_open_object, record_background_operation_memory_size, 1, jpeg_output_allocation);

unsigned int jpeg_current_output_allocation(int kind, int format, int aspect)
{
    return FM_StillJpeg_demanded(conversion_lookup_buffer_size(kind, format, aspect),
                                  JPEG_OUTPUT_MAX_BYTES);
}
/* The current-frame planner checks availability using this same result
 * before opening mode 10. Increasing only the later open would admit a
 * burst frame that the arena cannot actually reserve. */
FM_HOOK_CALL(record_current_open_reserve_resource, conversion_lookup_buffer_size, 1, jpeg_current_output_allocation);

/* 44-byte copied allocation descriptors at record_group_object_records.
 * The stock allocator publishes the requested extent in payload[2], and its
 * release path uses that same value, including after the setting changes. */
struct jpeg_output_record {
    short frame; unsigned short reserved_02;
    unsigned int group, mode;
    short code; unsigned short reserved_0e;
    unsigned int payload[7];
};
_Static_assert(sizeof(struct jpeg_output_record) == 44, "stock allocation record stride");
extern const struct jpeg_output_record record_group_object_records[512];

X70_SHARED unsigned int jpeg_output_reserved, jpeg_output_base, jpeg_output_owner;

unsigned int jpeg_owned_output_capacity(unsigned int destination)
{
    unsigned int i, capacity = 0;
    unsigned int physical = destination & ~(3u << 30);
    for (i = 0; i < 512; ++i) {
        const struct jpeg_output_record *record = &record_group_object_records[i];
        unsigned int base, available;
        if (!record->frame) break;
        if (record->code <= 0 || record->group != 0x22 ||
            (record->mode != 10 && record->mode != 11) ||
            record->payload[0] || record->payload[6] != (1u << 21))
            continue;
        base = record->payload[1] & ~(3u << 30);
        available = jpeg_output_extent_capacity(physical, base, record->payload[2],
                                                JPEG_OUTPUT_MAX_BYTES, 1u << 29);
        if (!available) continue;
        if (capacity) return 0; /* Ambiguous ownership never enlarges DMA. */
        capacity = available;
        jpeg_output_reserved = record->payload[2];
        jpeg_output_base = record->payload[1];
        jpeg_output_owner = (unsigned short)record->frame;
    }
    return capacity;
}

void jpeg_prepare_output_bound(struct metadata_request *request, unsigned int capacity)
{
    struct metadata_channel *channel = &request->channel_a0;
    /* The recovered channel name capacity_0c is an address: stock copies it
     * to JPEG output register +0x10c. desired_10 is DMA capacity (+0x110);
     * reserved_14 is channel8_complete's processed-byte acceptance bound. */
    if (!capacity) return;
    channel->desired_10 = capacity;
    channel->reserved_14 = capacity;
    /* This target drives scale selection only after a genuine encoder
     * error. Keep stock's reduction ratio so a zero-byte overflow advances
     * the retry instead of uploading the same tables again. */
    request->input_10->target_04 = jpeg_output_retry_target(capacity);
    *request->target_14 = (int)jpeg_output_retry_threshold(request->input_10->target_04);
}

FM_EVENT_DEFINE(FM_JpegScaleProposed);

int jpeg_preview_retry(struct metadata_request *request, int scale)
{
    FM_JpegScaleProposed_emit(&(struct FM_JpegScaleProposed){.request = request, .scale = &scale});
    return scale;
}
