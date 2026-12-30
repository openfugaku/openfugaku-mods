#ifndef FM_USER_COMMENT_H
#define FM_USER_COMMENT_H

#include <stdbool.h>
#include "fm_event.h"

/* The camera forms the Exif header of a saved JPEG, or of the preview a RAF
 * embeds. A subscriber that has a UserComment (tag 0x9286) for the picture
 * writes the whole value, its 8-byte character code included, to `value` and
 * its size to `*length`. A length left 0 saves what stock would. It can be
 * asked more than once for one header and gives the same answer each time. */
#define FM_USER_COMMENT_MAX 248u
struct FM_UserCommentQuery {
    unsigned char *value;       /* room for FM_USER_COMMENT_MAX bytes */
    unsigned int *length;
};
FM_EVENT(FM_UserCommentQuery, FM_EVENT_TASK, "header writer", 0, 0);

/* Whether this body's part writes a UserComment. */
bool FM_PictureMetadata_writesUserComment(void);

#endif
