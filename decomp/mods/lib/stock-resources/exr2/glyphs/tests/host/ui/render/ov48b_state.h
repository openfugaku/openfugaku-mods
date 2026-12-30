/* The font engine types raster.c reads, field for field as in
 * the stock header ui/render/ov48b_state.h, whose layout checks need 32-bit
 * pointers. */
#ifndef OV48B_STATE_H
#define OV48B_STATE_H
struct ov48b_text_configuration {
    unsigned int width, height;
    int mode;
    unsigned int advance;
    unsigned int colors[3];
    unsigned int background_style;
    int italic, underline;
    unsigned int underline_position, underline_width;
    int format;
};
struct ov48b_text_metrics { unsigned int width, height, auxiliary; };
struct ov48b_font_engine {
    int handle;
    int language;
    unsigned char foreground[4], edge[4], background[4];
};
extern struct ov48b_font_engine ov48b_font_engine;
#endif
