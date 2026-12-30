/* Host stand-in for the generated stock API: the font calls raster.c makes. */
#ifndef HOST_API_H
#define HOST_API_H
struct obj_019a;
struct list2_019a;
struct ov48b_text_configuration;
struct ov48b_text_metrics;
int overlay_font_object_get_option(struct obj_019a *object, int key);
int ov48b_configure_font(const struct ov48b_text_configuration *configuration);
int ov48b_get_text_metrics(const unsigned short *text, struct ov48b_text_metrics *metrics);
int overlay_font_prepare_bitmap(struct obj_019a *object, const unsigned short *text, int units,
                                int mode, struct list2_019a **bitmap, int, int, int, int, int);
#endif
