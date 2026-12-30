#ifndef FM_SOURCE_COMMENT_H
#define FM_SOURCE_COMMENT_H

/* Ask for the comment and, when there is one, fill the UserComment row's 256 bytes at `offset` in the
 * Exif IFD's source block. */
void FM_UserComment_fill(void *source, unsigned int offset);

#endif
