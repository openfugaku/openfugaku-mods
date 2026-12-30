#include "fm_settings_clip_length.h"
#include "clip_length.generated.h"

/* The generated enum reserves zero for UNSET. The choice starts at STOCK. */
bool FM_ClipLengthDecode(const char *text, size_t length, int *choice)
{
    settings_clip_length_t saved;
    if (json_parse_settings_clip_length_with_len(text, length, &saved))
        return false;
    *choice = saved.length >= SETTINGS_CLIP_LENGTH_LENGTH_STOCK
        ? (int)(saved.length - SETTINGS_CLIP_LENGTH_LENGTH_STOCK) : FM_CLIP_LENGTH_STOCK;
    return true;
}

int FM_ClipLengthEncode(int choice, struct x70_json_writer *writer)
{
    if (choice < 0 || choice >= FM_CLIP_LENGTH_CHOICES)
        return -22;
    settings_clip_length_t saved = {.length = SETTINGS_CLIP_LENGTH_LENGTH_STOCK + choice};
    return json_emit_settings_clip_length(&saved, 0, writer);
}
