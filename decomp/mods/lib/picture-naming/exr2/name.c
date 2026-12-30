#include "api.h"
#include "x70mod.h"
#include "../include/fm_picture_naming.h"

void string_append_n(char *destination, const char *source, int count);
FM_EVENT_DEFINE(FM_PictureNamed);

static void append_extension(char *destination, const char *source, int count)
{
    struct FM_PictureNamed named = {destination, source};
    string_append_n(destination, source, count);
    if (count == 5) FM_PictureNamed_emit(&named);
}

/* X70 1.10 and X-T10 1.31 RAW CROP FILE site: the first counted append
 * constructs the filename. A later append builds the diagnostic trace. */
FM_HOOK_CALL(record_process_capture_dimensions, string_append_n, 1, append_extension);
