#ifndef X70_MAKERNOTE_H
#define X70_MAKERNOTE_H
#include "x70_makernote_short.h"
struct exif_parser;
/* Runs after stock accepts a MakerNote IFD (directory, result: stock's size),
 * in registration order, for every image the camera parses. */
struct x70_makernote_reader {
    struct x70_makernote_reader *next;
    void (*parsed)(unsigned char *directory, unsigned char *tiff, struct exif_parser *parser, int result);
};
int x70_makernote_read(struct x70_makernote_reader *reader);

/* A count-1 tag added at its sorted place to captured MakerNotes (the
 * filtered writer); value runs as the tag is written. Register at init,
 * before the first capture; tags the stock table has are refused. */
struct x70_makernote_tag {
    struct x70_makernote_tag *next;
    unsigned short tag, type;
    unsigned int (*value)(void);
    unsigned int feature;
    /* Optional source-specific value. A negative result omits the tag. */
    int (*capture_value)(const void *source);
};
int x70_makernote_add(struct x70_makernote_tag *tag);
/* The registering mod's feature (lib/features): a hidden feature's tag is
 * left out, as stock writes no such tag. */
int x70_makernote_add_feature(struct x70_makernote_tag *tag, unsigned int feature);
#ifdef FM_FEATURE_KEY
#define x70_makernote_add(tag) x70_makernote_add_feature((tag), FM_FEATURE_KEY)
#endif
#endif
