#ifndef D_RANGE_PRIORITY_STRONG_API_H
#define D_RANGE_PRIORITY_STRONG_API_H
/* Luma-band layout of film_luma_bands' output (+0x5c bounds, +0x60 + 4i correction, +0x62 + 4i gain). */
struct drp_strong_bands { unsigned char bounds[4]; short corrections[5]; unsigned short gains[5]; };
#define DRP_STRONG_CAP 8191u   /* 13-bit gain-table fields (emulator/film_stage.py table_values) */
#endif
