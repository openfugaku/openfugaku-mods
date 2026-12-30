/* xpp_icons.h: mod icons under stock icon IDs on the X-T20 2.11, the X-T3 5.11, the X-T4 2.12 and
 * the X-T30 2.01 (README.md).
 *
 * Stock resolves an icon ID 0xff000000 + n through 12-byte records: n up to the main table's
 * last record from the main table, the last few IDs from a short second table, and every reader
 * refuses n above a bound. The body's word patches (xt20-211/icons.S, xt3-511/icons.S,
 * xt4-212/icons.S, xt30-201/icons.S) raise that bound to the card's last mod icon and point the
 * second table at xpp_icon_table: the stock second table restated (X-T20: the 0xadc record and
 * zero records for 0xadd..0xadf; X-T3: the 0xcdc record and zero records for 0xcdd..0xce6; X-T4:
 * the 0xe84 record; X-T30: the 0xce5 record and zero records for 0xce6..0xcef), then the icons
 * every mod on the card declares with XPP_ICON, sorted by name (IDs from 0xff000ae0 on the X-T20,
 * 0xff000ce7 on the X-T3, 0xff000e85 on the X-T4, 0xff000cf0 on the X-T30). Stock code draws
 * them; no mod code runs.
 */
#ifndef XPP_ICONS_H
#define XPP_ICONS_H

#ifndef XPP_ICON_STOCK_LAST_ID      /* a target header overrides the X-T20 value */
#define XPP_ICON_STOCK_LAST_ID 0xadc
#endif
enum {
    XPP_ICON_STOCK_LAST = XPP_ICON_STOCK_LAST_ID,       /* ICO_UNKNOWN2 (X-T20 0xadc) */
    XPP_ICON_FIRST = XPP_ICON_STOCK_LAST_ID + 4,        /* the first mod icon (X-T20 0xae0) */
};
/* The stock record layout: the getters read width +0, height +2, kind byte +4
 * (1: GVFF vector data) and the data pointer +8. */
struct xpp_icon_record {
    unsigned short width, height;
    unsigned int kind;
    const void *data;
};

/* Declares a GVFF icon. The link collects the icons of every mod on the card
 * and gives each its ID; XPP_ICON_WORD(name) is that ID word (0xff000000 | n),
 * a link-time constant for static data such as resource records or the
 * `quick_icons` of an lib/menu/xpp entry. */
#define XPP_ICON(name, width, height, gvff)                                     \
    XPP_ICON_EXTERN(name);                                                      \
    __attribute__((section(".xpp.icons." #name), used, aligned(4)))            \
    const struct xpp_icon_record name = { (width), (height), 1, (gvff) }
/* Makes an icon declared in another file usable with XPP_ICON_WORD. */
#define XPP_ICON_EXTERN(name) extern char name##__xpp_icon_id[]
#define XPP_ICON_WORD(name) ((unsigned int)name##__xpp_icon_id)

/* Keep a selected immutable GVFF payload in the icon table's region on an
 * SD card build. Reserve this for artwork that needs the table's budget. */
#define XPP_ICON_VECTOR_WITH_TABLE(name) \
    __attribute__((section(".xpp.icon_vectors." #name), aligned(4)))

/* An icon record filled at run time: zero until then (stock's refusal: width 0,
 * kind 0). A library that serves mod-built GVFF data (lib/xpp-icons/canvas) writes
 * width, height, kind 1 and the data pointer before submitting the ID; the
 * record lies in the mod region like every other. */
#define XPP_ICON_SLOT(name)                                                     \
    XPP_ICON_EXTERN(name);                                                      \
    __attribute__((section(".xpp.icons." #name), used, aligned(4)))            \
    struct xpp_icon_record name

/* The table the getters read as their second table (record 0 is the stock second table's first). */
extern const struct xpp_icon_record xpp_icon_table[];

#endif
