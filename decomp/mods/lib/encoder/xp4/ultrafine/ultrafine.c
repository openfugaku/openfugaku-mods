/* ULTRAFINE's tables on the X-Processor 4 (README.md): all-ones quantization tables for the first
 * attempt of the saved still's encode. The choice is ../../xpp/ultrafine-choice.
 *
 * metadata_submit_compression (overlay bank 2) stores the attempt's scale in history[index].value,
 * loads the option and the alternate flag, and calls the table builder with
 * (channel = request + 0xa0, scale, option, alternate). ../tables emits FM_StillJpegTables with the
 * four arguments before that call. For a selected still's first attempt the handler sets the scale
 * and history[index].value and lets stock build and store the tables, so the stock retry sequence
 * starts from the tables actually used. Every other submit runs stock unchanged. Request and
 * channel offsets and ownership: README.md. */
#include "fm_event.h"
#include "../../include/fm_still_jpeg.h"
#include "fm_ultrafine_attempt.h"

extern unsigned int jpeg_owned_output_capacity(unsigned int destination);
extern void jpeg_prepare_output_bound(unsigned int request, unsigned int capacity);

/* metadata_request: +0x04 attempts, +0x08 index (set to 1 by metadata_begin_compression before the
 * first submit), +0x0c kind byte (0 thumbnail, 1 primary, 2 secondary), +0x20 history {value, size}[],
 * +0xa0 channel, +0xe4 the descriptor's template tag (4 for the still capture's primary descriptor,
 * 0 for the thumbnail and the secondary). Channel: +0x0c width, +0x10 height, +0x20 destination,
 * +0x35 enabled. */
#define REQ_WORD(request, offset) (*(volatile unsigned int *)((request) + (offset)))
#define REQ_BYTE(request, offset) (*(volatile unsigned char *)((request) + (offset)))
#define CHANNEL_OFFSET 0xa0u

/* args: channel, scale, option, alternate; the handler may change the scale. */
static void prepare_scale(const struct FM_StillJpegTables *event)
{
    unsigned int *args = event->args;
    unsigned int channel = args[0], request = channel - CHANNEL_OFFSET, capacity;
    struct FM_UltrafineAttempt attempt;
    if (!FM_StillJpeg_ultrafineWatching()) return;
    if (REQ_BYTE(channel, 0x35) != 1) return;                           /* stock returns too */
    attempt = (struct FM_UltrafineAttempt){
        .kind = REQ_BYTE(request, 0x0c), .attempts = REQ_WORD(request, 0x04), .index = REQ_WORD(request, 0x08),
        .width = REQ_WORD(channel, 0x0c), .height = REQ_WORD(channel, 0x10),
        .scale = args[1], .option = args[2], .channel = channel, .tag = REQ_WORD(request, 0xe4)};
    /* A RAF preview can share the request, so the destination must have a live main allocation
     * before changing bounds or tables. */
    if (FM_StillJpeg_ultrafineFirstAttempt(&attempt) &&
        (capacity = jpeg_owned_output_capacity(REQ_WORD(channel, 0x20))) != 0) {
        jpeg_prepare_output_bound(request, capacity);
        args[1] = attempt.scale = FM_ULTRAFINE_SCALE;
        REQ_WORD(request, 0x20 + 8 * attempt.index) = FM_ULTRAFINE_SCALE;
        attempt.mode = FM_ULTRAFINE_CHANGED;
    }
    FM_StillJpeg_recordUltrafineAttempt(&attempt);
}
FM_ON(FM_StillJpegTables, prepare_scale);
