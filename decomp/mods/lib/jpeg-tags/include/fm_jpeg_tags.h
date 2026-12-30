#ifndef FM_JPEG_TAGS_H
#define FM_JPEG_TAGS_H

enum FM_JpegTagsDirectory { FM_JPEG_TAGS_IMAGE, FM_JPEG_TAGS_EXIF, FM_JPEG_TAGS_MAKERNOTE };

/* The value of a tag in a photo's JPEG file, of which the first `bytes` are in memory, and its size in bytes. Little-endian,
 * as Fujifilm writes it, at any alignment. 0 when the photo has no such tag, or its place is not in memory. */
const unsigned char *FM_JpegTags_find(const unsigned char *jpeg, unsigned int bytes, enum FM_JpegTagsDirectory directory,
                                      unsigned int tag, unsigned int *value_bytes);

#endif
