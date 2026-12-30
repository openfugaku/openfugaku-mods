#ifndef X70_MAKERNOTE_SHORT_H
#define X70_MAKERNOTE_SHORT_H

#define X70_MAKERNOTE_SHORT 3
#define X70_MAKERNOTE_LONG 4

/* The count-1 SHORT value of ``tag`` in a MakerNote IFD stock accepted
 * (``result`` is stock's size), or -1 when it is absent or malformed. */
int x70_makernote_short_value(const unsigned char *directory, int result, unsigned int tag);

/* Count-1 LONG. Returns 1 if present, 0 if absent or malformed. */
int x70_makernote_long_value(const unsigned char *directory, int result, unsigned int tag,
                             unsigned int *value);

#endif
