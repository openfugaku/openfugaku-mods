#ifndef FOCAL_FOOTER_H
#define FOCAL_FOOTER_H

enum Focal_FooterGlyphRole {
    FOCAL_FOOTER_GLYPH_INLINE,
    FOCAL_FOOTER_GLYPH_CONFIRM,
    FOCAL_FOOTER_GLYPH_CANCEL,
    FOCAL_FOOTER_GLYPH_Q_LONG_PRESS,
    /* The LEFT control: the stock pickers' SET key. */
    FOCAL_FOOTER_GLYPH_LEFT,
};

/* What a key's cap says. */
#define FOCAL_KEY_OK "OK"
#define FOCAL_KEY_BACK "BACK"
#define FOCAL_KEY_Q "Q"
#define FOCAL_KEY_UP "▲"
#define FOCAL_KEY_DOWN "▼"
#define FOCAL_KEY_LEFT "◀"
#define FOCAL_KEY_RIGHT "▶"

struct Focal_FooterHint {
    unsigned char glyph_role;
    unsigned int text_resource;
    const char *text; /* when stock has no caption: the label itself */
};

#endif
