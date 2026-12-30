/* Stock keeps a UserComment row in its Exif IFD table but never writes it
 * (its mode flags are empty and its length is 1). The table words below turn
 * the row on for the camera's writer modes and give it a callback; the
 * stock row filter is wrapped so the row exists only while a feature has a
 * comment. The comment is formed when the filter asks, which is while the
 * image task builds the header. */
#include "../../include/fm_user_comment.h"
#include <string.h>
#include "api.h"
#include "fm_event.h"
#include "x70mod.h"

FM_EVENT_DEFINE(FM_UserCommentQuery);

extern const unsigned char exif_subdirectory_table[];

struct exif_callback_result {
    unsigned int unknown_00, count_04, value_08;
};

#define USER_COMMENT_TAG 0x9286
#define EXIF_IFD_KIND 1
#define USER_COMMENT_ROW 20
#define ROW_SIZE 32

/* One workspace, used by the image task. */
static unsigned char comment[FM_USER_COMMENT_MAX];
static unsigned int comment_length;

bool FM_PictureMetadata_writesUserComment(void)
{
    return true;
}

/* Stock's per-row filter, asked once to count the rows and once to write them. */
static _Bool should_write(int kind, unsigned int tag, const struct exif_tag_source *source)
{
    if (kind == EXIF_IFD_KIND && tag == USER_COMMENT_TAG) {
        comment_length = 0;
        FM_UserCommentQuery_emit(&(struct FM_UserCommentQuery){comment, &comment_length});
        return comment_length && comment_length <= sizeof comment;
    }
    return exif_should_write_tag(kind, tag, source);
}

/* The row's callback: the writer places the value after the row and records
 * its offset, so the callback copies the bytes and sets the count. */
static void write_comment(const void *source, void *entry, unsigned char *destination,
                          const void *layout, struct exif_callback_result *result)
{
    (void)source; (void)entry; (void)layout;
    memcpy(destination, comment, comment_length);
    result->count_04 = comment_length;
}

#define ROW(field) ((unsigned int)exif_subdirectory_table + USER_COMMENT_ROW * ROW_SIZE + (field))
/* Mode flags 3 as the neighboring rows (the camera's JPEG header writers),
 * the value type stays undefined (7) with a length above the four inline
 * bytes, and the callback supplies the bytes. */
FM_HOOK_WORD(ROW(0), (0x3u << 16) | USER_COMMENT_TAG, USER_COMMENT_TAG, FM_PHASE_OVERLAYS);
FM_HOOK_WORD(ROW(4), (FM_USER_COMMENT_MAX << 16) | 7, (1u << 16) | 7, FM_PHASE_OVERLAYS);
FM_HOOK_WORD(ROW(8), (unsigned int)&write_comment, 0, FM_PHASE_OVERLAYS);
FM_HOOK_BL((unsigned int)&exif_write_filtered_directory + 0x124, should_write);
FM_HOOK_BL((unsigned int)&exif_write_filtered_directory + 0x1f0, should_write);
