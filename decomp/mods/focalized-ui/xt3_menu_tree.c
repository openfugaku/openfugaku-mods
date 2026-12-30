/* The stock menus of the X-T3 and X-T4 as a menu tree (lib/menu-provider-stock/xp4), registered once the
 * sections have started, and MENU STYLE X100VI: the shared menu stack (MenuStack, MenuTabsPage,
 * MenuRows, MenuPicker) drawing that tree, as the X70's Focalized UI draws its own.
 *
 * The stack reads everything through FM_Menu and FM_Action; this file holds what the stack asks
 * of a body: the grouped SHOOTING MENU, the tabs' rail, accents, resource captions and the rows
 * stock runs itself (handed to stock's own menu, xt3_stock_handoff.c). SET UP's FUJIMOD SET-UP
 * is lib/fujimod-setup-page's, with the X-T3's own rows (xt3_fujimod_setup.c); MY MENU is
 * lib/my-menu's, on the rail where stock's MY MENU tab is (xt3_my_menu.c). */
#include "MenuStack.h"
#include "menu_tabs.h"
#include "menu_rows.h"
#include "menu_live_picker.h"
#include "my_menu_views.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "fm_menu_declarations.h"
#include "fm_stock_menu.h"
#include "fm_stock_menu_xp4.h"
#include "focal_components.h"
#include "fm_focal_host.h"
#include "focal_theme_assets.h"
#include "focal_stock_text.h"
#include "x70_action_resources.h"
#include "x70_glyphs.h"
#include "focal_xpp_menu_model.h"
#include "focal_xt3_menu_model.h"
#include "focal_xt3_quick_model.h"
#include "x70_menu.h"
#include "xpp_settings.h"
#include "xt3_tone_curve.h"
#include "xt3_film_icons.h"
#include "xt3_menu_style.h"
#include "xt3_caption_text.h"
#include "xt3_wheel_editor.h"
#include <string.h>

/* xt3_root.c: the tree is the open page; hand a row to stock's menu; open EDIT/SAVE QUICK MENU. */
extern int Focalized_xt3RootTreeUp(void);
extern void Focalized_xt3StockHandoff(const struct Focalized_Xt3StockRoute *route);
extern void Focalized_xt3RootOpenQuickEdit(void (*returns)(void));
extern int Focalized_xt3RootOpenMenu(void);
/* xt3_stock_handoff.c */
extern void Focalized_xt3StockHandoffReturns(void (*returned)(void));

/* xt3_select_slot.c: what follows a setting the menu has just stored. */
extern void Focalized_xt3SettingApplied(unsigned int property);
#ifdef FOCAL_XP4_PROPERTY_EVF_LEVEL
extern void setp_apply_row(unsigned int property, unsigned int row);
#endif

void FM_StockMenu_xp4Applied(unsigned int property)
{
#ifdef FOCAL_XP4_PROPERTY_EVF_LEVEL
    /* EVF BRIGHTNESS: stock's slider sends each level to the finder. Its setter stores the level and sends it
     * only while the finder shows the picture; the setter of MANUAL always sends the stored one. */
    if (property == FOCAL_XP4_PROPERTY_EVF_LEVEL)
        setp_apply_row(FOCAL_XP4_PROPERTY_EVF_BRIGHTNESS, FOCAL_XP4_EVF_BRIGHTNESS_MANUAL);
#endif
    Focalized_xt3SettingApplied(property);
}

/* One frame pass of the toolkit reads the menu; keys and work between passes read it as it is then. */
uint32_t FM_StockMenu_xp4ReadingPass(void)
{
    return Focal_framePass();
}

/* A page that opens walks all its rows by the last opening's answers; xt3_root.c has them checked. */
void Focalized_rowsReadEarlier(int on) { FM_StockMenu_xp4AnswersKept(on); }

int Focalized_xt3TreeAnswersOwed(void) { return FM_StockMenu_xp4AnswersOwed(); }

void Focalized_xt3TreeAnswersCheck(void)
{
    Focalized_xppRowMasksBegin(); /* stock is asked for a setting's choices once (xp4_choice_check.c) */
    (void)FM_StockMenu_xp4AnswersCheck();
    Focalized_xppRowMasksEnd();
}

static void xt3_menu_tree_start(void)
{
    FM_StockMenu_boot();
}

XPP_LATE_START(xt3_menu_tree_start);

/* ---- SHOOTING MENU: the REC tabs' rows in sections ----------------------- */

/* The X100VI look lists the rows of I.Q., AF/MF, SHOOTING, FLASH and MOVIE as one SHOOTING MENU,
 * each section under a raised group row (FM_StockMenu_xp4Section names the sections and their
 * rows). A section is computed row `section + 1`; its row `row` is `(section + 1) << 10 | (row + 1)`,
 * a link to the provider's row. A section of the movie position's tabs, or of the still ones, reads
 * hidden while the STILL/MOVIE lever is at the other. The sections are read when the menu first asks for them and kept
 * until it closes. */
enum { XT3_SECTIONS = 12, XT3_SECTION_SHIFT = 10, XT3_SECTION_ROWS = (1u << XT3_SECTION_SHIFT) - 1u };

struct xt3_sections {
    unsigned int count;                         /* sections */
    unsigned short first[XT3_SECTIONS + 1];     /* where each section's rows start in `rows` */
    const char *title[XT3_SECTIONS];            /* null: the tab page's own */
    FM_MenuId page[XT3_SECTIONS];               /* the tab whose rows each lists */
    FM_MenuId rows[];
};

static struct xt3_sections *xt3_sections;

static const struct xt3_sections *xt3_shooting(void)
{
    const char *title;
    FM_MenuId page;
    unsigned int section, total = 0;
    int listed;
    if (xt3_sections) return xt3_sections;
    for (section = 0; section < XT3_SECTIONS; ++section) {
        if ((listed = FM_StockMenu_xp4Section(section, &title, &page, 0, 0)) < 0) break;
        if (listed > (int)XT3_SECTION_ROWS) return 0;
        total += (unsigned int)listed;
    }
    xt3_sections = FM_FocalHost_allocate(sizeof *xt3_sections + total * (unsigned int)sizeof(FM_MenuId));
    if (!xt3_sections) return 0;
    xt3_sections->count = section;
    xt3_sections->first[0] = 0;
    for (section = 0; section < xt3_sections->count; ++section) {
        FM_MenuId *rows = xt3_sections->rows + xt3_sections->first[section];
        listed = FM_StockMenu_xp4Section(section, &xt3_sections->title[section], &xt3_sections->page[section],
                                         rows, total - xt3_sections->first[section]);
        xt3_sections->first[section + 1] = (unsigned short)(xt3_sections->first[section] + (unsigned int)listed);
    }
    return xt3_sections;
}

static void xt3_shooting_release(void)
{
    FM_FocalHost_free(xt3_sections);
    xt3_sections = 0;
}

int Focalized_xt3ShootingCount(uint32_t parent)
{
    const struct xt3_sections *sections = xt3_shooting();
    if (!sections) return 0;
    if (!parent) return (int)sections->count;
    return parent <= sections->count ? sections->first[parent] - sections->first[parent - 1u] : 0;
}

uint32_t Focalized_xt3ShootingItem(uint32_t parent, int index)
{
    return parent ? parent << XT3_SECTION_SHIFT | (uint32_t)(index + 1) : (uint32_t)(index + 1);
}

uint32_t Focalized_xt3ShootingParent(uint32_t item)
{
    return item >> XT3_SECTION_SHIFT;
}

void Focalized_xt3ShootingNode(uint32_t item, struct FM_MenuNode *out)
{
    const struct xt3_sections *sections = xt3_shooting();
    const unsigned int section = (item >> XT3_SECTION_SHIFT ? item >> XT3_SECTION_SHIFT : item) - 1u;
    const unsigned int row = (item & XT3_SECTION_ROWS) - 1u;
    FM_MenuId target;
    out->status = FM_MenuStatus_HIDDEN;
    if (!sections || section >= sections->count || !FM_StockMenu_xp4TabInUse(sections->page[section])) return;
    if (!(item >> XT3_SECTION_SHIFT)) {
        const char *title = sections->title[section];
        unsigned int length = 0;
        out->kind = FM_MenuKind_GROUP;
        out->status = FM_MenuStatus_ENABLED;
        if (!title) {
            struct FM_MenuNode page;
            if (FM_Menu_readRowNow(sections->page[section], &page) == FM_MenuRead_OK) out->label = page.label;
            return;
        }
        while (title[length] && length + 1 < sizeof out->label.utf8) {
            out->label.utf8[length] = title[length];
            ++length;
        }
        out->label.utf8[length] = 0;
        return;
    }
    if (row >= (unsigned int)(sections->first[section + 1] - sections->first[section])) return;
    target = sections->rows[sections->first[section] + row];
    out->kind = FM_MenuKind_LINK;
    out->status = FM_MenuStatus_ENABLED;
    out->target = target;
    out->label.utf8[0] = 0;
    out->label.resource = 0;
    out->icon = (struct FM_Icon){0};
    out->child_count = 0;
    out->action = FM_ACTION_NONE;
}

FM_MENU(xt3_shooting,
    PAGE("SHOOTING MENU",
        ROWS(Focalized_xt3ShootingCount, Focalized_xt3ShootingNode, Focalized_xt3ShootingItem,
             Focalized_xt3ShootingParent)),
    INTERFACE);

/* Each grouped tab shows the SHOOTING MENU, from its first section on. */
FM_MenuId Focalized_pageArrangement(FM_MenuId page)
{
    const struct xt3_sections *sections = xt3_shooting();
    for (unsigned int section = 0; sections && section < sections->count; ++section)
        if (sections->page[section] == page) return FM_MENU_xt3_shooting;
    return page;
}

FM_MenuId Focalized_arrangementSection(FM_MenuId page)
{
    const struct xt3_sections *sections = xt3_shooting();
    for (unsigned int section = 0; sections && section < sections->count; ++section)
        if (sections->page[section] == page) return FM_Id_make(FM_MENU_xt3_shooting__rows, (uint16_t)(section + 1u));
    return FM_MENU_NONE;
}

/* ---- The tabs ------------------------------------------------------------ */

static int xt3_is_page(FM_MenuId id, struct FM_MenuNode *node)
{
    return FM_Menu_getNode(id, node) == FM_Result_DONE && node->kind == FM_MenuKind_PAGE &&
        node->status != FM_MenuStatus_HIDDEN;
}

/* SET UP is blue, as stock draws it, MY MENU purple; every other REC tab red. */
int Focalized_pageAccent(FM_MenuId page)
{
    return page == FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP) ? FOCAL_ACCENT_BLUE :
        page == FM_Id_make(FM_MENU_my_menu, 0) ? FOCAL_ACCENT_MY_MENU : FOCAL_ACCENT_RED;
}

/* The rail: one entry per tab the root shows, with the pictogram stock's tab title starts with
 * (U+F2xx) and a rule above SET UP. MY MENU shows its profile's glyph. */
int Focalized_pageRail(FM_MenuId page, struct Focalized_RailEntry *out)
{
    const FM_MenuId root = FM_Menu_getRootId();
    struct FM_MenuNode node;
    int index, count = 0;
    (void)page;
    for (index = 0; count < FOCALIZED_RAIL_ENTRIES; ++index) {
        const FM_MenuId id = FM_Menu_getChildId(root, index);
        const unsigned char *title;
        if (id == FM_MENU_NONE) break;
        if (!xt3_is_page(id, &node)) continue;
        if (id == FM_Id_make(FM_MENU_my_menu, 0)) {
            unsigned int profile;
            out[count] = (struct Focalized_RailEntry){
                .glyph = Focalized_myMenuGlyph(&profile), .tab = (unsigned char)count,
                .page = (unsigned char)count, .accent = FOCAL_ACCENT_MY_MENU,
            };
            ++count;
            continue;
        }
        title = (const unsigned char *)x70_action_resource_caption(node.label.resource, 0);
        out[count] = (struct Focalized_RailEntry){
            .glyph = title && title[0] == 0xefu && title[1] && title[2] ?
                (unsigned int)(title[0] & 0x0fu) << 12 | (unsigned int)(title[1] & 0x3fu) << 6 |
                    (title[2] & 0x3fu) : 0,
            .tab = (unsigned char)count,
            .page = (unsigned char)count,
            .accent = (unsigned char)Focalized_pageAccent(id),
            .divider = id == FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP),
        };
        ++count;
    }
    return count;
}

/* Where the menu shows from: the tab, and whether the rail has focus. MenuTabsPage moves the rail
 * between the SHOOTING MENU's tabs itself (the rows move to the tab's section); every other move
 * along the stock rail comes here, and shows that tab: the stack mounts again on it, with the rail
 * focused (a keyed remount; the old stack leaves its nodes). */
static FM_MenuId xt3_tab = FM_MENU_NONE;
static unsigned int xt3_mount;
static unsigned char xt3_rail;

int Focalized_pageRailSelected(unsigned int tab)
{
    const FM_MenuId root = FM_Menu_getRootId();
    struct FM_MenuNode node;
    unsigned int shown = 0;
    for (int index = 0;; ++index) {
        const FM_MenuId id = FM_Menu_getChildId(root, index);
        if (id == FM_MENU_NONE) return 1;
        if (!xt3_is_page(id, &node)) continue;
        if (shown++ != tab) continue;
        xt3_tab = id;
        xt3_rail = 1;
        ++xt3_mount;
        FM_FocalHost_redraw();
        return 1;
    }
}

/* A row's value takes at most half the row (its ink runs from x 129 to x 691 on the camera, 562
 * pixels) and condenses into it; the label condenses into what the value leaves. Without a bound
 * the two ran past the screen's edge (RAW RECORDING with LOSSLESS COMPRESSED, on the camera). */
enum { XT3_VALUE_MAX_WIDTH = 280 };

unsigned int Focalized_rowValueMaxWidth(void) { return XT3_VALUE_MAX_WIDTH; }

#ifdef FOCAL_XT3_SHORT_ROW_NAMES
/* The X-T4's English names and values that do not fit a row beside each other at the list's letter
 * width, as pairs: stock's words, then what a row shows in their place (its page, its options and
 * stock's own menus keep the whole name). The first match of each pair counts, in this order, so a
 * longer phrase stands before the words it holds. A text no pair names stays as it is and condenses,
 * as every other language's does. Ended by an empty string. In the code region, which has the room. */
static const char xt4_row_words[] __attribute__((section(".text.xt4_row_words,\"a\",%progbits @"))) =
    "TIMER SHOOTING EXPOSURE\0EXP.\0"
    "MODULATION OPTIMIZER\0MODULATION OPT.\0"
    "SELECT CUSTOM SETTING\0CUSTOM SETTING\0"
    "DISTORTION CORRECTION\0DISTORTION\0"
    "ILLUMINATION CORRECTION\0ILLUM. CORR.\0"
    "STORE AF MODE BY\0AF BY\0"
    "FOCUS AREA ONLY\0AREA ONLY\0"
    "NUMBER OF FOCUS\0FOCUS\0"
    "EYE PRIORITY\0EYE\0"
    "DIGITAL SPLIT\0SPLIT\0"
    "PEAK HIGHLIGHT\0PEAK\0"
    "INTERLOCK SPOT\0SPOT\0"
    "DEPTH-OF-FIELD SCALE\0DEPTH-OF-FIELD\0"
    "FORMAT BASIS\0FORMAT\0"
    "PRIORITY SELECTION\0PRIORITY\0"
    "TOUCH SCREEN MODE\0TOUCH SCREEN\0"
    "TOUCH SHOOTING\0SHOOTING\0"
    "BKT SELECT\0BKT\0"
    "LOSSLESS COMPRESSED\0LOSSLESS\0"
    "WIRELESS COMMUNICATION\0WIRELESS COMM.\0"
    "FLASH FUNCTION SETTING\0FLASH FUNCTION\0"
    "/CONTINUOUS\0/CONT.\0"
    "SPEED BURST\0SPEED\0"
    "X CROP)\0X)\0"
    "ADV. FILTER SETTING\0ADV. FILTER\0"
    "PARTIAL COLOR\0PARTIAL\0"
    "E-FRONT + MECHANICAL + ELECTRONIC\0EF+MS+ES\0"
    "MECHANICAL + ELECTRONIC\0MS+ES\0"
    "E-FRONT + MECHANICAL\0EF+MS\0"
    "E-FRONT CURTAIN SHUTTER\0E-FRONT CURTAIN\0"
    "MECHANICAL SHUTTER\0MECHANICAL\0"
    "ELECTRONIC SHUTTER\0ELECTRONIC\0"
    "EYE REMOVAL\0EYE REM.\0"
    "LOCK MODE\0LOCK\0"
    "LOCK WITH \0\0"
    "LED LIGHT SETTING\0LED LIGHT\0"
    "AF ASSIST+\0ASSIST+\0"
    "PREVIEW EXP./WB IN MANUAL MODE\0PREVIEW IN MANUAL\0"
    "PREVIEW EXP./WB\0EXP./WB\0"
    "APERTURE UNIT FOR CINEMA LENS\0CINEMA LENS UNIT\0"
    "INDICATORS DISP.\0INDICATORS\0"
    "INDICATORS MODE\0INDICATORS\0"
    "FRAMING GUIDELINE\0FRAMING GUIDE\0"
    "DUAL DISPLAY SETTING\0DUAL DISPLAY\0"
    "INFORMATION CONTRAST ADJ.\0INFO CONTRAST\0"
    "AMBIENT LIGHTING\0AMBIENT\0"
    "Q MENU BACKGROUND\0Q BACKGROUND\0"
    "FOCUS LEVER SETTING\0FOCUS LEVER\0"
    "SELECTOR BUTTON SETTING\0SELECTOR BUTTON\0"
    "RING OPERATION\0RING OPER.\0"
    "CONSTANT SPEED ZOOM/FOCUS (Fn) OPERATION\0ZOOM/FOCUS (Fn)\0"
    "SPEED FOCUS (Fn)\0SPEED FOCUS\0"
    "SPEED ZOOM (Fn)\0SPEED ZOOM\0"
    "CONSTANT SPEED\0CONST. SPEED\0"
    "ACTIVE WHILE PRESSING\0PRESS & HOLD\0"
    "START/STOP SWITCH\0START/STOP\0"
    "FOCUS CONTROL RING\0FOCUS RING\0"
    "AE&AF ON\0ON\0"
    "AWB ON\0ON\0"
    "RING SETTING (A)\0RING (A)\0"
    "APERTURE SETTING\0APERTURE\0"
    "SELECT & SMARTPHONE TRANSFER ORDER\0SEL. & TRANSFER\0"
    "SMARTPHONE TRANSFER ORDER\0TRANSFER ORDER\0"
    "1 BUTTON SETTING\0" "1 BUTTON\0" /* apart: \01 would be one character */
    "TOUCH SCREEN AREA SETTINGS\0TOUCH AREA\0"
    "SELECTED FUNCTION\0SELECTED\0"
    "/TIME DIFFERENCE\0/TIME DIFF.\0"
    "BOOST SETTING\0BOOST\0"
    "EVF/LCD RESOLUTION PRIORITY\0RESOLUTION\0"
    "EVF FRAME RATE PRIORITY\0EVF FRAME RATE\0"
    "EVF/LCD LOW LIGHT PRIORITY\0LOW LIGHT\0"
    "TETHER SHOOTING\0TETHER\0"
    "WIRELESS TETHER FIXED\0WIRELESS TETHER\0"
    "USB RAW CONV./BACKUP RESTORE\0USB RAW/BACKUP\0"
    "AUTO POWER OFF TEMP\0POWER OFF TEMP\0"
    "CARD SLOT SETTING\0CARD SLOT\0"
    "SELECT SLOT(\0SLOT(\0"
    "SELECT PAIRING DESTINATION\0PAIRING DEST.\0"
    "AUTO IMAGE TRANSFER\0AUTO TRANSFER\0"
    "SMARTPHONE LOCATION\0LOCATION\0"
    "IMAGE TRANSFER WHILE\0TRANSFER WHILE\0"
    "RESIZE IMAGE\0RESIZE\0"
    "LENS FUNCTION (Fn)\0LENS (Fn)\0"
    "WIRELESS ACCESS\0ACCESS\0"
    "DESTINATION PC\0PC\0"
    "DETAILS OF PREVIOUS\0PREVIOUS\0"
    "CONNECTION MODE\0CONNECTION\0"
    ".265(HEVC)\0.265\0"
    "CROP MAGNIFICATION\0CROP\0"
    "OPTIMIZED CONTROL\0OPT. CTRL\0"
    "DELETE(RAW SLOT1/JPG SLOT2)\0DELETE\0"
    "INTERNAL/EXTERNAL MIC LEVEL ADJUSTMENT\0INT./EXT. MIC LEVEL\0";

/* What a row has for its name and its value, in layout units: the page from the rail to the right
 * edge without its two margins; and what stays free between them (ListItem's label padding and gap). */
enum { XT4_ROW_ROOM = 566, XT4_ROW_BETWEEN = 24 };

/* The pairs' lengths, read once: a page's rows ask for some 60 pairs each, twice a layout. */
enum { XT4_ROW_WORDS = 128 };
static struct { unsigned char from, to; } xt4_row_lengths[XT4_ROW_WORDS + 1];

static unsigned long long xt4_letter(char at) { return 1ull << ((unsigned char)at & 63u); }

static void xt4_shorten(char *text)
{
    unsigned long long letters = 0;
    const char *from = xt4_row_words;
    unsigned int index;
    if (!xt4_row_lengths[0].from)
        for (index = 0; index < XT4_ROW_WORDS && *from; ++index) {
            xt4_row_lengths[index].from = (unsigned char)strlen(from);
            from += xt4_row_lengths[index].from + 1u;
            xt4_row_lengths[index].to = (unsigned char)strlen(from);
            from += xt4_row_lengths[index].to + 1u;
        }
    for (const char *at = text; *at; ++at) letters |= xt4_letter(*at);
    from = xt4_row_words;
    for (index = 0; xt4_row_lengths[index].from; ++index) {
        const unsigned int length = xt4_row_lengths[index].from, shorter = xt4_row_lengths[index].to;
        const char *to = from + length + 1u;
        if (letters & xt4_letter(*from))
            for (char *at = text; *at; ++at) {
                if (*at != *from || strncmp(at, from, length)) continue;
                memcpy(at, to, shorter);
                memmove(at + shorter, at + length, strlen(at + length) + 1u);
                for (at = text, letters = 0; *at; ++at) letters |= xt4_letter(*at);
                break;
            }
        from = to + shorter + 1u;
    }
}

/* Half the row bounds a value only while its name needs the other half: beside a short name the
 * value takes what is left (L1 and CONTINUOUS MODE). */
void Focalized_rowFit(struct Focal_Row *row)
{
    /* None outside a layout: MenuRows reports a row focused between two frames from there, for its text alone. */
    const struct Focal_Theme *theme = Focal_theme();
    xt4_shorten(row->label.utf8);
    xt4_shorten(row->value.utf8);
    if (theme && row->value.utf8[0]) {
        const Clay_String label = Focal_modelString(&row->label);
        Clay_TextElementConfig font = {.fontSize = theme->text_size, .wrapMode = CLAY_TEXT_WRAP_NONE};
        const int left = XT4_ROW_ROOM - XT4_ROW_BETWEEN - (int)Focal_measureText(
            (Clay_StringSlice){.chars = label.chars, .baseChars = label.chars, .length = label.length}, &font).width;
        if (left > XT3_VALUE_MAX_WIDTH) row->value_max_width = (unsigned short)left;
    }
}
#endif

/* The X-T3 cannot draw the chevron's vector yet: no row shows one. */
int Focalized_rowDisclosure(FM_MenuId id)
{
    (void)id;
    return 0;
}
unsigned short Focalized_pageRailWidth(void) { return Focal_theme()->list_left; }
/* No stock list is followed: the stack owns its rows' position. */
unsigned int Focalized_nativeMenuTop(void) { return 0; }
void Focalized_nativeMenuFollow(FM_MenuId id, unsigned int row)
{
    (void)id;
    (void)row;
}

/* ---- Captions and icons ------------------------------------------------- */

/* A stock resource caption (a node's label, an option's caption). */
const char *x70_action_resource_caption(unsigned int resource, int omit_icon)
{
    static char text[FOCAL_TEXT_BYTES];
    (void)omit_icon;
    return resource && Focalized_xt3ResourceText(resource, text, sizeof text) ? text : 0;
}

/* The provider's labels and captions: stock's text, its narrow glyphs for ASCII read as ASCII
 * (SELF-TIMER's 2 SEC). A label, value or option keeps its pictograms (IMAGE SIZE's L 3:2,
 * PROVIA/STANDARD's logo), which the stock font draws within the text; a DYNAMIC RANGE caption
 * drops the repeated percentage because its badge glyph already draws the number; a tab's title
 * leaves out the mark it begins with, which the rail draws (Focalized_pageRail). */
/* A blank at a text's end keeps a value off its column and condenses an option beside its neighbours: a space, or the
 * empty glyph stock ends CUSTOM 1 to 7 with, where a body names it. */
static unsigned int xt3_without_blanks(const char *text, unsigned int length)
{
#ifdef FOCAL_XT3_BLANK_GLYPH
    char blank[5];
    const unsigned int bytes = x70_utf8_encode(blank, FOCAL_XT3_BLANK_GLYPH);
#endif
    for (;;) {
#ifdef FOCAL_XT3_BLANK_GLYPH
        if (length > bytes && !memcmp(text + length - bytes, blank, bytes)) {
            length -= bytes;
            continue;
        }
#endif
        if (length < 2u || text[length - 1u] != ' ') return length;
        --length;
    }
}

/* The length of the pictograms (stock's private characters, U+E000 to U+F8FF) a caption begins with when a word follows
 * them at once: stock's row leaves no room between the two. 0 for any other caption, a film's logo with "/STANDARD" too. */
static unsigned int xt3_pictograms_before_word(const char *text)
{
#ifdef FOCAL_XT3_PICTOGRAM_SPACE
    unsigned int at = 0;
    while (((unsigned char)text[at] == 0xeeu || ((unsigned char)text[at] == 0xefu && (unsigned char)text[at + 1u] < 0xa4u)) &&
           text[at + 1u] && text[at + 2u]) at += 3u;
    /* "4ch AUDIO" begins a word too; a number beside its sign (4K) does not. */
    const int word = (text[at] >= 'A' && text[at] <= 'Z') || (text[at] >= '0' && text[at] <= '9' && text[at + 1u] >= 'a' && text[at + 1u] <= 'z');
    return at && word ? at : 0u;
#else
    (void)text;
    return 0;
#endif
}

#ifdef FOCAL_XT3_PICTOGRAM_SPACE
extern unsigned int xpp_menu_title_icon(unsigned int word) __attribute__((weak)); /* lib/menu */

/* A mod's button function begins its title with one of stock's pictograms, for stock's lists. Where the item has an icon of its
 * own, the row shows that icon in the pictogram's place, as FUNCTION (Fn) SETTING does beside the button. */
static int xt3_title_with_own_icon(uint32_t resource, const char *text, unsigned int pictograms, char *out, unsigned int capacity)
{
    char badge[5];
    unsigned int at = 0, from = pictograms;
    if (!pictograms || !xpp_menu_title_icon ||
        !Focalized_xt3IconGlyph(xpp_menu_title_icon(resource), FOCALIZED_XT3_ICON_BADGE, badge) ||
        strlen(badge) + 1u + strlen(text + from) >= capacity) return 0;
    for (; badge[at]; ++at) out[at] = badge[at];
    out[at++] = ' ';
    while ((out[at++] = text[from++]) != 0) {}
    return 1;
}
#endif

int FM_StockMenu_xp4ResourceText(uint32_t resource, enum FM_StockMenuXp4TextRole role, char *out,
                                 unsigned int capacity)
{
    char text[FOCAL_TEXT_BYTES];
    const char *from = text;
    unsigned int length = 0, space = 0;
    if (!capacity || !Focalized_xt3ResourceAsciiText(resource, text, sizeof text)) return 0;
    if (role == FM_STOCK_MENU_TEXT_TITLE) from = Focal_StockText_afterPictograms(text);
    else if (role == FM_STOCK_MENU_TEXT_CAPTION) xt3_strip_dr_suffix(text);
    if (role == FM_STOCK_MENU_TEXT_CAPTION) space = xt3_pictograms_before_word(from);
#ifdef FOCAL_XT3_PICTOGRAM_SPACE
    if (xt3_title_with_own_icon(resource, from, space, out, capacity)) return 1;
#endif
    if (space) --capacity;
    while (from[length] && length + 1 < capacity) ++length;
    /* Never end inside a character. */
    while (length && from[length] && ((unsigned char)from[length] & 0xc0u) == 0x80u) --length;
    length = xt3_without_blanks(from, length);
    if (space >= length) space = 0;
    for (unsigned int at = 0; at < length; ++at) out[at + (space && at >= space)] = from[at];
    if (space) out[space] = ' ';
    out[length + (space != 0)] = 0;
    return 1;
}

/* SELECT CUSTOM SETTING lists the slots as "CUSTOM n" and two marks; a slot EDIT CUSTOM NAME named
 * reads "Cn" and its name, as MENU STYLE STOCK's rows read it (xt3_menu_screen.c). */
enum { XT3_CUSTOM_SELECT_PROPERTY = FOCAL_XP4_PROPERTY_CUSTOM_SELECT, XT3_CUSTOM_SLOTS = 7 };

int FM_StockMenu_xp4OptionText(unsigned int property, unsigned int key, char *out, unsigned int capacity)
{
    char name[FOCAL_TEXT_BYTES];
    unsigned int at = 0;
    if (property != XT3_CUSTOM_SELECT_PROPERTY || key >= XT3_CUSTOM_SLOTS || capacity < 4u ||
        !Focalized_xt3MenuCustomName(key, name, sizeof name))
        return 0;
    out[0] = 'C';
    out[1] = (char)('1' + key);
    out[2] = ' ';
    for (; name[at] && at + 4u < capacity; ++at) out[3 + at] = name[at];
    out[3 + at] = 0;
    return 1;
}

#ifdef FOCAL_XP4_PROPERTY_PAIRING_DELETE
/* DELETE PAIRING REG. lists the paired devices: stock keeps the name of each in a string setting of its own. */
extern int setp_get_string(unsigned int property, char *out, unsigned int length, unsigned int slot);

int FM_StockMenu_xp4CommandText(unsigned int property, unsigned int key, char *out, unsigned int capacity)
{
    enum { DEVICES = 7 };
    if (property != FOCAL_XP4_PROPERTY_PAIRING_DELETE || key >= DEVICES || capacity < 2u) return 0;
    memset(out, 0, capacity);
    (void)setp_get_string(FOCAL_XP4_PROPERTY_DEVICE_NAMES + key, out, capacity - 1u, 0);
    return out[0] != 0;
}
#endif

unsigned int Focalized_customBadge_x70_110(unsigned int *glyph)
{
    (void)glyph;
    return 0;
}
unsigned int Focalized_x70TabBadgeGlyph(unsigned int title) { (void)title; return 0; }
enum Focal_AssetRole Focalized_x70AssetRole(unsigned int artwork) { (void)artwork; return FOCAL_ASSET_NONE; }
enum Focal_AssetRole Focalized_x70TabRole(unsigned int artwork) { (void)artwork; return FOCAL_ASSET_NONE; }
int Focalized_x70AssetResolve(enum Focal_AssetRole role, struct Focal_ResolvedAsset *out)
{
    (void)role;
    (void)out;
    return 0;
}
int Focalized_menuIconGlyph(unsigned int glyph) { (void)glyph; return 0; }
void Focalized_menuRowIcon(struct Focal_Row *row, unsigned int icon)
{
    row->icon_vector = icon;
}
/* An option stock draws by an icon alone (F-Log/HLG RECORDING, the 4K and FULL HD outputs, AREA
 * SETTING's places) shows that icon's badge, drawn within the text by the glyph atlas
 * (xt3_film_icons.c), as MENU STYLE STOCK draws it. */
void Focalized_menuOptionLabel(struct Focal_Row *row, const char *caption, unsigned int icon)
{
    char badge[5];
    if ((!caption || !caption[0]) && Focalized_xt3IconGlyph(icon, FOCALIZED_XT3_ICON_BADGE, badge)) {
        Focal_textSet(&row->label, badge);
        row->icon_vector = 0;
        return;
    }
    Focal_textSet(&row->label, caption);
    row->icon_vector = icon;
}

/* A value whose option is an icon alone shows the icon's badge, as stock's row does. */
int Focalized_menuArtworkText(unsigned int artwork, char *out, unsigned int capacity)
{
    char badge[5];
    unsigned int length = 0;
    if (!Focalized_xt3IconGlyph(artwork, FOCALIZED_XT3_ICON_BADGE, badge)) return 0;
    while (badge[length]) ++length;
    if (length >= capacity) return 0;
    for (unsigned int at = 0; at <= length; ++at) out[at] = badge[at];
    return 1;
}

/* ---- Views the X-T3 does not draw yet ------------------------------------ */

/* The stock tree names neither view: the Fn assignment sheet comes with its own step
 * (XT3-FOCAL-PARITY.md). Sliders and live pickers are xt3_live_views.c's, value editors xt3_wheel_editor.c's. */
void MenuConfirmation(const struct FM_MenuView *view) { (void)view; }
void MenuFnAssignment(const struct FM_MenuView *view) { (void)view; }
void Focalized_MenuRowQuery_answer(void) {}

/* ---- Rows stock runs itself ---------------------------------------------- */

/* A stock command, a value whose options stock draws or runs itself (it has no action), or a page of
 * rows without captions that no editor here draws opens stock's own menu at its row: the row reads as a
 * hand-off page. A mod's command row runs in place. A value on a stock live picker table shows on the
 * live picker. The tone-curve mod's TONE CURVE row, and a body's own page of HIGHLIGHT and SHADOW, shows
 * on the tone curve editor, a page that draws itself whole. */
static void xt3_tone_curve_page(struct FM_MenuNode *node)
{
    node->kind = FM_MenuKind_PAGE;
    node->detail_view = FM_VIEW_Xt3ToneCurve;
    node->action = FM_ACTION_NONE;
    node->child_count = 0;
    Focalized_xt3ToneCurveSummary(0u, node->value.utf8);
}

#ifdef FOCAL_XP4_PROPERTY_HIGH_SPEED_REC
extern const char *high_speed_rec_text(void); /* stock's "4x 59.94P", in a buffer of its own */

/* FULL HD HIGH SPEED REC's ON is chosen with the rates it has; RIGHT opens them. */
const char *Focalized_optionPageMark(FM_MenuId page)
{
    static char mark[5];
    return FM_StockMenu_xp4PageProperty(page) == FOCAL_XP4_WHEELS_HIGH_SPEED_REC &&
        Focalized_xt3IconGlyph(FOCAL_XP4_ICON_ARROW_RIGHT, FOCALIZED_XT3_ICON_BADGE, mark) ? mark : 0;
}
#endif

void FM_StockMenu_xp4Views(FM_MenuId id, struct FM_MenuNode *node)
{
    if (node->kind == FM_MenuKind_PAGE && FM_StockMenu_xp4ToneEditor(id)) {
        xt3_tone_curve_page(node);
        return;
    }
#ifdef FOCAL_XP4_PROPERTY_GRAIN_EFFECT
    /* GRAIN EFFECT: two plain lists side by side on a screen of stock's, whose rows have no captions. Here
     * they are two rows. */
    if (node->kind == FM_MenuKind_PAGE && FM_StockMenu_xp4PageProperty(id) == FOCAL_XP4_PROPERTY_GRAIN_EFFECT)
        return;
    if (node->kind == FM_MenuKind_VALUE && !node->label.utf8[0]) {
        const unsigned int property = FM_StockMenu_xp4OptionProperty(id);
        if (property == FOCAL_XP4_PROPERTY_GRAIN_ROUGHNESS) strcpy(node->label.utf8, "ROUGHNESS");
        else if (property == FOCAL_XP4_PROPERTY_GRAIN_SIZE) strcpy(node->label.utf8, "SIZE");
    }
#endif
    if (node->kind == FM_MenuKind_PAGE) {
        /* MOVIE MODE's row reads its size and rate badges, as stock's row does. */
        unsigned int movie[2];
        char size[5], rate[5];
        if (Focalized_xt3MenuMovieModeIcons(FM_StockMenu_xp4PageProperty(id), movie) &&
            Focalized_xt3IconGlyph(movie[0], FOCALIZED_XT3_ICON_BADGE, size) &&
            Focalized_xt3IconGlyph(movie[1], FOCALIZED_XT3_ICON_BADGE, rate)) {
            strcpy(node->value.utf8, size);
            strcat(node->value.utf8, rate);
        }
        /* A page whose rows have no captions, nor any from the body, is a screen stock draws itself (DATE/TIME,
         * INTERVAL TIMER SHOOTING), as MENU STYLE STOCK reads it: an editor here draws its wheels, and any other
         * opens stock's own menu there. */
        if (Focalized_xt3WheelPage(FM_StockMenu_xp4PageProperty(id))) {
            node->detail_view = FM_VIEW_MenuEditor;
            node->child_count = 0;
        } else if (FM_StockMenu_xp4Uncaptioned(id)) {
            node->detail_view = FM_VIEW_StockScreen;
            node->child_count = 0;
        }
        return;
    }
#ifdef FOCAL_XP4_PROPERTY_HIGH_SPEED_REC
    /* FULL HD HIGH SPEED REC reads its slow motion and rate while it is on, as stock's row does. */
    if (node->kind == FM_MenuKind_VALUE && FM_StockMenu_xp4OptionProperty(id) == FOCAL_XP4_PROPERTY_HIGH_SPEED_REC &&
        Focalized_xppShownKey(FOCAL_XP4_PROPERTY_HIGH_SPEED_REC) == 0) {
        const char *text = high_speed_rec_text();
        if (text && text[0] && strlen(text) < sizeof node->value.utf8) strcpy(node->value.utf8, text);
    }
#endif
    if (node->kind == FM_MenuKind_VALUE && FM_StockMenu_xp4Live(node->action)) {
        node->detail_view = FM_VIEW_MenuLivePicker;
        return;
    }
    if ((node->kind == FM_MenuKind_VALUE || node->kind == FM_MenuKind_COMMAND) && Focalized_xt3ToneCurveRow(id)) {
        xt3_tone_curve_page(node);
        return;
    }
    if (node->kind == FM_MenuKind_COMMAND ? FM_StockMenu_xp4ModCommand(node->action) :
        node->kind != FM_MenuKind_VALUE || FM_StockMenu_xp4HasAction(node->action))
        return;
    node->kind = FM_MenuKind_PAGE;
    node->detail_view = FM_VIEW_StockScreen;
    node->action = FM_ACTION_NONE;
    node->child_count = 0;
}

static FM_MenuId xt3_handoff_row = FM_MENU_NONE;

/* Where the next opening starts when it is not the first tab: the pages and row a hand-off left
 * (XT3_AT_PLACE), or one value alone, over the live image (XT3_AT_VALUE, a function button's). */
enum { XT3_PLACE_PAGES = 8 };
enum { XT3_AT_START, XT3_AT_PLACE, XT3_AT_VALUE };
static FM_MenuId xt3_place[XT3_PLACE_PAGES], xt3_place_row = FM_MENU_NONE;
static int xt3_place_pages;
static unsigned char xt3_open_at;

static void xt3_handoff_returned(void)
{
    xt3_open_at = XT3_AT_PLACE;
    if (!Focalized_xt3RootOpenMenu()) xt3_open_at = XT3_AT_START;
}

int Focalized_xt3TreeOpenValue(unsigned int property);
int Focalized_xt3TreeOpenValue(unsigned int property)
{
    const struct xt3_sections *sections = xt3_shooting();
    struct FM_MenuNode node;
    for (unsigned int section = 0; sections && section < sections->count; ++section) {
        if (!FM_StockMenu_xp4TabInUse(sections->page[section])) continue;
        for (unsigned int row = sections->first[section]; row < sections->first[section + 1]; ++row) {
            const FM_MenuId id = sections->rows[row];
            if (FM_StockMenu_xp4OptionProperty(id) != property) continue;
            if (FM_Menu_getNode(id, &node) != FM_Result_DONE || node.kind != FM_MenuKind_VALUE ||
                node.status != FM_MenuStatus_ENABLED || !FM_StockMenu_xp4Live(node.action)) return 0;
            xt3_place_row = id;
            xt3_open_at = XT3_AT_VALUE;
            return 1;
        }
    }
    return 0;
}
void Focalized_xt3TreeOpenNowhere(void);
void Focalized_xt3TreeOpenNowhere(void) { xt3_open_at = XT3_AT_START; }

/* On the UI task, after the frame that opened the row: the page closes and stock's menu walks to
 * the row; EDIT/SAVE QUICK MENU opens Q's assignment page instead, where the body names the slots'
 * functions for it. */
static void xt3_handoff(void)
{
    const struct menu_table *tables[FOCALIZED_XT3_STOCK_ROUTE_LEVELS];
    unsigned int keys[FOCALIZED_XT3_STOCK_ROUTE_LEVELS], count, level;
    struct Focalized_Xt3StockRoute route = {0};
    const FM_MenuId row = xt3_handoff_row;
    xt3_handoff_row = FM_MENU_NONE;
    if (row == FM_MENU_NONE || !Focalized_xt3RootTreeUp()) return;
    if (FM_StockMenu_xp4QuickSlots(row) && Focalized_xt3QuickAssignCount()) {
        Focalized_xt3RootOpenQuickEdit(0);
        return;
    }
    count = FM_StockMenu_xp4Route(row, tables, keys, FOCALIZED_XT3_STOCK_ROUTE_LEVELS);
    if (!count) {
        Focalized_MenuStack_requestBack();
        return;
    }
    if (count > 1 && FM_StockMenu_xp4RunsAtOnce(row)) --count; /* stock's list of it, and the person's own OK */
    route.count = count;
    route.command = FM_StockMenu_xp4Command(row) != 0;
    for (level = 0; level < count; ++level) {
        route.table[level] = tables[level];
        route.row[level] = keys[level];
    }
    xt3_place_pages = Focalized_MenuStack_place(xt3_place, XT3_PLACE_PAGES, &xt3_place_row);
    Focalized_xt3StockHandoff(&route);
    if (xt3_place_pages) Focalized_xt3StockHandoffReturns(xt3_handoff_returned);
}

/* The number of slots is chosen: Q's assignment page, whose BACK comes back to the row. */
static void xt3_quick_edit(void)
{
    if (!Focalized_xt3RootTreeUp()) return;
    xt3_place_pages = Focalized_MenuStack_place(xt3_place, XT3_PLACE_PAGES, &xt3_place_row);
    Focalized_xt3RootOpenQuickEdit(xt3_place_pages ? xt3_handoff_returned : 0);
}

int Focalized_xt3TreeQuickEdit(void)
{
    return Focalized_xt3QuickAssignCount() && !x70_menu_post(xt3_quick_edit);
}

/* The menu shows one value alone: the live image is behind it, whatever its picker. */
int Focalized_xt3TreeValueAlone(void) { return xt3_open_at == XT3_AT_VALUE; }

int Focalized_xt3TreeHandOff(FM_MenuId id)
{
    if (xt3_handoff_row == id) return 1;
    xt3_handoff_row = id;
    if (!x70_menu_post(xt3_handoff)) return 1;
    xt3_handoff_row = FM_MENU_NONE;
    return 0;
}

/* The stack shows the row's detail: ask for the hand-off once. */
void StockScreen(const struct FM_MenuView *view)
{
    (void)Focalized_xt3TreeHandOff(view->id);
}
FM_MENU_VIEW(StockScreen);

/* ---- The menu ------------------------------------------------------------ */

/* Where the next opening starts: the first tab, or FUJIMOD SET-UP's MENU STYLE after a style
 * switch. */
static int xt3_open_at_style;

void Focalized_xt3TreeOpenAtStyle(void) { xt3_open_at_style = 1; }

int Focalized_xt3StyleCount(void) { return FOCALIZED_XT3_STYLES; }

/* Focus moved: MY MENU's pin buttons pin the focused row. A SHOOTING MENU row links to stock's row,
 * which is the one pinned (the interface's own rows are never named). */
static void xt3_selected(void *context, FM_MenuId row, uint32_t option, int rail)
{
    struct FM_MenuNode node;
    (void)context;
    (void)option;
    if (FM_Id_number(row) == FM_MENU_xt3_shooting__rows && FM_Menu_getNode(row, &node) == FM_Result_DONE &&
        node.kind == FM_MenuKind_LINK)
        row = node.target;
    Focalized_myMenuSelected(row, rail);
}

void Focalized_xt3TreeMenu(void (*closed)(void *), void *context)
{
    const FM_MenuId root = FM_Menu_getRootId();
    FM_MenuId path[2] = {FM_MENU_NONE, FM_MENU_NONE}, focused = FM_MENU_NONE;
    struct FM_MenuNode node;
    int index, count = 1;
    if (xt3_open_at == XT3_AT_VALUE && xt3_tab == FM_MENU_NONE) {
        Focalized_myMenuConfigure();
        FOCAL_KEYED(xt3_mount)
            MENU_STACK(.root = xt3_place_row, .option = FM_ACTION_NONE, .focused = FM_MENU_NONE,
                       .closed = closed, .context = context);
        return;
    }
    if (xt3_open_at == XT3_AT_PLACE && xt3_tab == FM_MENU_NONE) {
        Focalized_myMenuConfigure();
        FOCAL_KEYED(xt3_mount)
            MENU_STACK(.root = root, .option = FM_ACTION_NONE, .focused = xt3_place_row, .path = xt3_place,
                       .path_count = xt3_place_pages, .no_step_from_none = 1, .no_prefetch = 1,
                       .closed = closed, .selected = xt3_selected, .app_key = Focalized_myMenuKey,
                       .context = context);
        return;
    }
    if (xt3_tab != FM_MENU_NONE) {
        path[0] = xt3_tab;
    } else if (xt3_open_at_style) {
        path[0] = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP);
        path[1] = FM_MENU_fujimod_setup;
        focused = FM_MENU_xt3_menu_style;
        count = 2;
    } else {
        for (index = 0; path[0] == FM_MENU_NONE; ++index) {
            const FM_MenuId id = FM_Menu_getChildId(root, index);
            if (id == FM_MENU_NONE) break;
            if (xt3_is_page(id, &node)) path[0] = id;
        }
    }
    Focalized_myMenuConfigure();
    FOCAL_KEYED(xt3_mount)
        MENU_STACK(.root = root, .option = FM_ACTION_NONE, .focused = focused, .path = path,
                   .path_count = path[0] == FM_MENU_NONE ? 0 : count, .rail = xt3_rail,
                   .no_step_from_none = 1, .no_prefetch = 1, .closed = closed,
                   .selected = xt3_selected, .app_key = Focalized_myMenuKey, .context = context);
}

/* The hidden warm-up (xt3_root.c) shows tab `tab` (1 on, from the rail's second) and answers 1, or 0
 * when the rail has no such tab: then, and for 0, the menu starts at its first tab as it did. */
int Focalized_xt3TreeWarmTab(unsigned int tab)
{
    const FM_MenuId root = FM_Menu_getRootId(), was = xt3_tab;
    struct FM_MenuNode node;
    unsigned int shown = 0;
    xt3_tab = FM_MENU_NONE;
    for (int index = 0; tab && xt3_tab == FM_MENU_NONE; ++index) {
        const FM_MenuId id = FM_Menu_getChildId(root, index);
        if (id == FM_MENU_NONE) break;
        if (xt3_is_page(id, &node) && shown++ == tab) xt3_tab = id;
    }
    if (xt3_tab != was) ++xt3_mount;
    return xt3_tab != FM_MENU_NONE;
}

/* The menu opens: the sections are read again. Closing frees them, but the stack leaves its pages on the
 * next step after that, and each page left reads them once more. */
void Focalized_xt3TreeOpening(void)
{
    xt3_shooting_release();
    FM_StockMenu_xp4AnswersOpening();
}

/* The menu closed: the next opening starts at the first tab again. */
void Focalized_xt3TreeClosed(void)
{
    xt3_shooting_release();
    xt3_open_at_style = 0;
    xt3_handoff_row = FM_MENU_NONE;
    xt3_open_at = XT3_AT_START;
    xt3_tab = FM_MENU_NONE;
    xt3_rail = 0;
}
