#ifndef X70_ICONS_H
#define X70_ICONS_H

#include "x70_vectors.h"

#define X70_ICON_ID(index) ((0xfeu << 24) | ((unsigned int)(index) & 0x00ffffffu))

/* Stable icon IDs use the 24-bit FNV-1a hash of each SVG filename stem. */
#define X70_ICON_CAMERA X70_ICON_ID(0xbe984eu)
#define X70_ICON_WRENCH X70_ICON_ID(0x5810f4u)
#define X70_ICON_PLAYBACK X70_ICON_ID(0x8a43ecu)
#define X70_ICON_PLAY X70_ICON_ID(0xcbd863u)
#define X70_ICON_DOUBLE_CHEVRON X70_ICON_ID(0x1533f0u)
#define X70_ICON_DISCLOSURE X70_ICON_ID(0xd91bd8u)
#define X70_ICON_CHEVRON_DOWN X70_ICON_ID(0x9f72ddu)
#define X70_ICON_CHEVRON_LEFT X70_ICON_ID(0x8fdf08u)
#define X70_ICON_CHEVRON_RIGHT X70_ICON_ID(0x70c49du)
#define X70_ICON_ARROW_RIGHT X70_ICON_ID(0xa8b4efu)
#define X70_ICON_SWAP_ARROWS X70_ICON_ID(0x148a91u)
#define X70_ICON_INFINITY X70_ICON_ID(0xad5579u)
#define X70_ICON_CHECK X70_ICON_ID(0x711c47u)
#define X70_ICON_POINTER X70_ICON_ID(0x5f792au)
#define X70_ICON_POINTER_OUTLINE X70_ICON_ID(0xea67bbu)
#define X70_ICON_POINTER_GLOW_INNER X70_ICON_ID(0x45b429u)
#define X70_ICON_POINTER_GLOW_MIDDLE X70_ICON_ID(0x343812u)
#define X70_ICON_POINTER_GLOW_OUTER X70_ICON_ID(0x06872au)
#define X70_ICON_SHIFT X70_ICON_ID(0x019347u)
#define X70_ICON_SHIFT_ON X70_ICON_ID(0x8d8ad1u)
#define X70_ICON_CAPS_LOCK X70_ICON_ID(0xdf8402u)
#define X70_ICON_DELETE X70_ICON_ID(0xc2444au)
#define X70_ICON_LOCK X70_ICON_ID(0x0d7842u)
#define X70_ICON_WIFI X70_ICON_ID(0x286448u)
#define X70_ICON_WIFI_1 X70_ICON_ID(0x71b64cu)
#define X70_ICON_WIFI_2 X70_ICON_ID(0x71bb05u)
#define X70_ICON_CARET_LEFT X70_ICON_ID(0x6921a0u)
#define X70_ICON_CARET_RIGHT X70_ICON_ID(0x1a1655u)
#define X70_ICON_DIAL_LEFT X70_ICON_ID(0x42ce75u)
#define X70_ICON_DIAL_RIGHT X70_ICON_ID(0xce0f8eu)
#define X70_ICON_DIAL_REAR_PUSH X70_ICON_ID(0x99efabu)

#define X70_ICON_PENCIL X70_ICON_ID(0x627a04u)
#define X70_ICON_EXPAND X70_ICON_ID(0xfaaee1u)
#define X70_ICON_COLLAPSE X70_ICON_ID(0xc648deu)
#define X70_ICON_FILM_ROLL X70_ICON_ID(0x06a50fu)
#define X70_ICON_FILM_RAW X70_ICON_ID(0x10fee2u)
#define X70_ICON_FILM_CUSTOM X70_ICON_ID(0xc72047u)
#define X70_ICON_FILM_TONE_CURVE X70_ICON_ID(0x886f78u)
#define X70_ICON_FILM_COLOR X70_ICON_ID(0xb5d613u)
#define X70_ICON_FILM_COLOR_MIX X70_ICON_ID(0x33fbfau)
#define X70_ICON_FILM_SATURATION_TONE X70_ICON_ID(0x8b0a35u)
#define X70_ICON_FILM_CHANNELS X70_ICON_ID(0xa529d4u)
#define X70_ICON_WB_WHITE_PRIORITY X70_ICON_ID(0xbdcdf7u)
#define X70_ICON_WB_AMBIENCE_PRIORITY X70_ICON_ID(0x59f22eu)
/* Stock's menu tabs, by what they hold (fm_stock_menu_pages.h); the
 * camera, the wrench and playback are the icons above. */
#define X70_ICON_TAB_IMAGE_QUALITY X70_ICON_ID(0x0145b8u)
#define X70_ICON_TAB_AF_MF X70_ICON_ID(0x6531f0u)
#define X70_ICON_TAB_FLASH X70_ICON_ID(0xeee765u)
#define X70_ICON_TAB_MOVIE X70_ICON_ID(0xd3241bu)
#define X70_ICON_TAB_AUDIO X70_ICON_ID(0x3e37ddu)
#define X70_ICON_TAB_TIME_CODE X70_ICON_ID(0x35110cu)
#define X70_ICON_TAB_NETWORK X70_ICON_ID(0x5a9fe9u)
#define X70_ICON_TAB_MY_MENU X70_ICON_ID(0x094bb7u)

/* The icon of a stock menu tab, by the tab's number in fm_stock_menu_pages.h
 * (enum FM_StockMenuTab, the same on every body); 0 for none. */
static inline unsigned int x70_icons_stock_tab(unsigned int identity)
{
    static const unsigned int icons[] = {
        0u,
        X70_ICON_TAB_IMAGE_QUALITY,  /* FM_STOCK_MENU_TAB_IMAGE_QUALITY */
        X70_ICON_TAB_AF_MF,          /* FM_STOCK_MENU_TAB_AF_MF */
        X70_ICON_CAMERA,             /* FM_STOCK_MENU_TAB_SHOOTING */
        X70_ICON_TAB_FLASH,          /* FM_STOCK_MENU_TAB_FLASH */
        X70_ICON_TAB_MOVIE,          /* FM_STOCK_MENU_TAB_MOVIE */
        X70_ICON_TAB_AUDIO,          /* FM_STOCK_MENU_TAB_AUDIO */
        X70_ICON_TAB_TIME_CODE,      /* FM_STOCK_MENU_TAB_TIME_CODE */
        X70_ICON_WRENCH,             /* FM_STOCK_MENU_TAB_SETUP */
        X70_ICON_TAB_NETWORK,        /* FM_STOCK_MENU_TAB_NETWORK */
        X70_ICON_TAB_MY_MENU,        /* FM_STOCK_MENU_TAB_MY_MENU */
        X70_ICON_PLAYBACK,           /* FM_STOCK_MENU_TAB_PLAYBACK */
    };
    return identity < sizeof icons / sizeof icons[0] ? icons[identity] : 0u;
}
#define X70_ICON_PLAYBACK_GROUP X70_ICON_ID(0xdc20c0u)
#define X70_ICON_PLAYBACK_PICK X70_ICON_ID(0xbeef0cu)
#define X70_ICON_PLAYBACK_REJECT X70_ICON_ID(0xe51c82u)
#define X70_ICON_PLAYBACK_GRID X70_ICON_ID(0xebeab5u)
#define X70_ICON_PLAYBACK_PICKS X70_ICON_ID(0x9304edu)
#define X70_ICON_PLAYBACK_DAYS X70_ICON_ID(0x755c96u)
#define X70_ICON_PLAYBACK_ZOOM X70_ICON_ID(0x51d8deu)
/* An owned icon can be drawn turned by quarter turns with the same generated
 * path data, so an arrow direction needs no second artwork. The top byte
 * marks the turn and the low 24 bits keep the source icon's ID. */
#define X70_ICON_TURN_90 0xf9000000u
#define X70_ICON_TURN_180 0xfa000000u
#define X70_ICON_TURN_270 0xfb000000u
#define X70_ICON_EDIT_LIGHT X70_ICON_ID(0xd2a16eu)
#define X70_ICON_EDIT_COLOR X70_ICON_ID(0xbff05du)
#define X70_ICON_EDIT_DETAIL X70_ICON_ID(0xef063bu)
#define X70_ICON_EDIT_CROP X70_ICON_ID(0xb2f664u)
#define X70_ICON_EDIT_STRAIGHTEN X70_ICON_ID(0xc17ee7u)
#define X70_ICON_EDIT_CLOSE X70_ICON_ID(0xc463d6u)
#define X70_ICON_EDIT_LUT X70_ICON_ID(0x8e9a43u)
#define X70_ICON_EDIT_GRAIN X70_ICON_ID(0x872085u)
#define X70_ICON_EDIT_PUSH X70_ICON_ID(0x9ed21au)
#define X70_ICON_EDIT_DR X70_ICON_ID(0x38c8c8u)
#define X70_ICON_EDIT_HIGHLIGHT X70_ICON_ID(0x7a2436u)
#define X70_ICON_EDIT_SHADOW X70_ICON_ID(0xc81c42u)
#define X70_ICON_EDIT_CLARITY X70_ICON_ID(0xdf96dau)
#define X70_ICON_EDIT_WB X70_ICON_ID(0x5f09ffu)
#define X70_ICON_EDIT_SHIFT_R X70_ICON_ID(0xe29c5fu)
#define X70_ICON_EDIT_SHIFT_B X70_ICON_ID(0xe2b58fu)
#define X70_ICON_EDIT_CHROME X70_ICON_ID(0x9b5ff0u)
#define X70_ICON_EDIT_FX_BLUE X70_ICON_ID(0xb987e1u)
#define X70_ICON_EDIT_NR X70_ICON_ID(0x20d07au)
#define X70_ICON_EDIT_SKIN X70_ICON_ID(0x6aad6fu)
#define X70_ICON_EDIT_ASPECT X70_ICON_ID(0x748252u)
#define X70_ICON_EDIT_ZOOM X70_ICON_ID(0xc66411u)
#define X70_ICON_EDIT_PAN X70_ICON_ID(0xb23669u)
#define X70_ICON_EDIT_GRID X70_ICON_ID(0x6c42f2u)
#define X70_ICON_EDIT_MARKER X70_ICON_ID(0x7be100u)
#define X70_ICON_EDIT_VARIANTS X70_ICON_ID(0xbdc938u)
#define X70_ICON_EDIT_CLONE X70_ICON_ID(0xccac4fu)
#define X70_ICON_EDIT_COMPARE X70_ICON_ID(0xd1eb11u)
#define X70_ICON_EDIT_UNDO X70_ICON_ID(0x4ee6d8u)
#define X70_ICON_EDIT_REDO X70_ICON_ID(0xc709b2u)
#define X70_ICON_EDIT_REVERT X70_ICON_ID(0x5513acu)
#define X70_ICON_EDIT_LENS X70_ICON_ID(0xb54996u)
#define X70_ICON_EDIT_KELVIN X70_ICON_ID(0x2684ebu)
#define X70_ICON_EDIT_APPLY X70_ICON_ID(0x5394e2u)
#define X70_ICON_EDIT_SLOT X70_ICON_ID(0xaf626eu)
#define X70_ICON_EDIT_LOAD X70_ICON_ID(0x0c74c2u)
#define X70_ICON_EDIT_SAVE X70_ICON_ID(0xae3817u)
#define X70_ICON_EDIT_HALATION X70_ICON_ID(0xcd1dc0u)
#define X70_ICON_EDIT_MIST X70_ICON_ID(0x464ad3u)
#define X70_ICON_EDIT_LEAKS X70_ICON_ID(0x7bbb52u)
#define X70_ICON_EDIT_VIGNETTE X70_ICON_ID(0x4c0dd8u)
#define X70_ICON_EDIT_ROLLOFF X70_ICON_ID(0xa64aeau)
#define X70_ICON_TURNED(id, turns) \
    (((turns) == 1u ? X70_ICON_TURN_90 : \
      (turns) == 2u ? X70_ICON_TURN_180 : X70_ICON_TURN_270) | \
     ((id) & 0x00ffffffu))

static inline unsigned int x70_icons_turns(unsigned int id)
{
    switch (id >> 24) {
    case X70_ICON_TURN_90 >> 24: return 1u;
    case X70_ICON_TURN_180 >> 24: return 2u;
    case X70_ICON_TURN_270 >> 24: return 3u;
    default: return 0u;
    }
}

static inline unsigned int x70_icons_turn_source(unsigned int id)
{
    return x70_icons_turns(id) ? (X70_ICON_ID(0) | (id & 0x00ffffffu)) : id;
}

struct x70_icon_path_definition {
    const unsigned char *segments;
    const short *coordinates;
    unsigned short segment_count;
    unsigned short coordinate_count;
    unsigned short stroke_width;
    unsigned short stroke_miter_limit;
    unsigned short stroke_cap;
    unsigned short stroke_join;
    unsigned short fill_rule;
    unsigned char paint_modes;
};

struct x70_icon_definition {
    const char *name;
    unsigned int id;
    unsigned short path_count;
    const struct x70_icon_path_definition *paths;
};

extern const struct x70_icon_definition x70_icon_definitions[];
extern const unsigned int x70_icon_definition_count;

/* A mod's own icons beside the library's, on the bodies that rasterize icons on the CPU. A mod's
 * asset generator writes the table with tools/focalized_ui/icons.py; an ID is the hash of the SVG's name in the 0xfe
 * namespace, as above. One table, and it must stay valid. */
void x70_icons_add(const struct x70_icon_definition *definitions, unsigned int count);

/* Immutable outline silhouettes use 0xfc IDs. Width expands the source
 * stroke on each side, in 1/16 of the SVG's 24-unit viewBox. */
unsigned int x70_icons_outline_id(unsigned int source, unsigned int width);
unsigned int x70_icons_outline_source(unsigned int id);
unsigned int x70_icons_outline_width(unsigned int id);

/* Adds named icon paths to the same atlas cache used for stock vectors. */
int x70_icons_ensure(struct x70_vectors *vectors, const unsigned int *ids,
                     unsigned int count, unsigned int height);

/* Map a stock tab vector to its owned icon ID and one-based tab number. */
int x70_icons_tab_lookup(unsigned int stock_vector, unsigned int *icon,
                         unsigned char *number);

#endif
