#include "../../include/fm_user_comment.h"
#include "fm_event.h"

FM_EVENT_DEFINE(FM_UserCommentQuery);

bool FM_PictureMetadata_writesUserComment(void)
{
    return false;
}
