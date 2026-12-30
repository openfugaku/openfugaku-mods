#ifndef FM_XPP_NATIVE_FONT_H
#define FM_XPP_NATIVE_FONT_H

/* Target adapter ABI.
 * X70 has a different configuration and private bitmap layout. */
struct FM_XppFontConfiguration {
    unsigned int width, height;
    unsigned char mode, reserved[3];
    unsigned int advance, colors[3];
    unsigned char background_style, italic, underline, reserved_flag;
    unsigned int underline_position, underline_width;
    int format;
};
struct FM_XppFontRequest {
    unsigned int capacity;
    void *pixels;
    unsigned int extra_width, extra_height;
};
_Static_assert(sizeof(struct FM_XppFontConfiguration) == 0x2c, "XPP font configuration");
_Static_assert(__builtin_offsetof(struct FM_XppFontConfiguration, italic) == 0x1d, "XPP italic byte");
#if __SIZEOF_POINTER__ == 4
_Static_assert(sizeof(struct FM_XppFontRequest) == 16, "XPP caller-buffer request");
#endif

extern void *volatile focal_font_active_handle;
extern unsigned char focal_font_colors[12];
int ov48b_configure_font(const struct FM_XppFontConfiguration *configuration);
int ov48b_get_text_metrics(const unsigned short *text, unsigned int *metrics);
int overlay_font_object_get_option(void *handle, unsigned int key);
int focal_font_rasterize(const unsigned short *text, struct FM_XppFontRequest *request, unsigned int mode);

#endif
