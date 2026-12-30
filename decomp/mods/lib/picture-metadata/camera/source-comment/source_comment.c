/* Both Cortex-A7 generations write a table row without a callback from the IFD's source block. */
#include <string.h>
#include "fm_event.h"
#include "x70mod.h"
#include "../../include/fm_user_comment.h"
#include "fm_source_comment.h"

FM_EVENT_DEFINE(FM_UserCommentQuery);

enum { FM_USER_COMMENT_ROW_BYTES = 256 };
_Static_assert(FM_USER_COMMENT_MAX <= FM_USER_COMMENT_ROW_BYTES, "the comment must fit the row's bytes");

X70_SHARED volatile unsigned int FM_UserComment_writes, FM_UserComment_lastLength;   /* checks */

bool FM_PictureMetadata_writesUserComment(void)
{
    return true;
}

void FM_UserComment_fill(void *source, unsigned int offset)
{
    unsigned char *slot = (unsigned char *)source + offset;
    unsigned int length = 0;
    if (!source) return;
    FM_UserCommentQuery_emit(&(struct FM_UserCommentQuery){slot, &length});
    if (!length || length > FM_USER_COMMENT_MAX) return;
    memset(slot + length, 0, FM_USER_COMMENT_ROW_BYTES - length);
    FM_UserComment_lastLength = length;
    ++FM_UserComment_writes;
}
