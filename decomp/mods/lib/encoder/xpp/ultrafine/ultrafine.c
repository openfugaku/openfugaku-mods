/* ULTRAFINE's tables on X-Processor Pro (README.md): all-ones quantization tables for the first
 * attempt of the saved still's encode. The choice is ../ultrafine-choice.
 *
 * An entry hook on metadata_prepare_tables(channel, scale, option, alternate), whose
 * only caller is metadata_submit_compression; it passes request + 0xa0, and has just stored
 * the attempt's scale in history[index].value. For a selected
 * still's first attempt the hook sets the scale argument and history[index].value and
 * lets stock build and store the tables, so the stock retry sequence starts from the tables
 * actually used (X70 output.c does the same with its own fill). Every other call runs stock
 * unchanged. Request and channel offsets and ownership: output-boundary.md. */
#include "fm_hook.h"
#include "fm_ultrafine_attempt.h"

#pragma GCC target("general-regs-only")

extern unsigned int jpeg_owned_output_capacity(unsigned int destination);
extern void jpeg_prepare_output_bound(unsigned int request, unsigned int capacity);

/* metadata_request (XPP channel fields): +0x04 attempts, +0x08 index (set to 1
 * by metadata_begin_compression before the first submit), +0x0c kind (0 thumbnail, 1 primary,
 * 2 secondary), +0x20 history {value, size}[], +0xa0 channel, +0xd8 the descriptor's template
 * tag (4 for the still capture's primary template, 0 for the REC preview, playback and the
 * other encoder tasks). Channel: +0x0c width, +0x10 height, +0x18 destination, +0x29 enabled. */
#define REQ_WORD(request, offset) (*(volatile unsigned int *)((request) + (offset)))

int jpeg_max_prepare_tables(unsigned int *args)
{
    unsigned int channel = args[0], request = channel - 0xa0u, capacity;
    struct FM_UltrafineAttempt attempt;
    if (!FM_StillJpeg_ultrafineWatching()) return 0;
    if (*(volatile unsigned char *)(channel + 0x29) != 1) return 0;     /* stock returns too */
    attempt = (struct FM_UltrafineAttempt){
        .kind = REQ_WORD(request, 0x0c), .attempts = REQ_WORD(request, 0x04), .index = REQ_WORD(request, 0x08),
        .width = REQ_WORD(channel, 0x0c), .height = REQ_WORD(channel, 0x10),
        .scale = args[1], .option = args[2], .channel = channel, .tag = REQ_WORD(request, 0xd8)};
    /* The X-E3 RAF preview shares the still's kind, tag and request address, so the destination
     * must have a live main allocation before changing bounds or tables. */
    if (FM_StillJpeg_ultrafineFirstAttempt(&attempt) &&
        (capacity = jpeg_owned_output_capacity(REQ_WORD(channel, 0x18))) != 0) {
        jpeg_prepare_output_bound(request, capacity);
        args[1] = attempt.scale = FM_ULTRAFINE_SCALE;
        REQ_WORD(request, 0x20 + 8 * attempt.index) = FM_ULTRAFINE_SCALE;
        attempt.mode = FM_ULTRAFINE_CHANGED;
    }
    FM_StillJpeg_recordUltrafineAttempt(&attempt);
    return 0;
}
FM_HOOK_ENTRY_ARGS(metadata_prepare_tables, jpeg_max_prepare_tables);
