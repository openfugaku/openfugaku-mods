/* What FUJIMOD SET-UP's views share: type sizes and colors, formatted text,
 * the pieces more than one view draws, and the color settings' options. */
#ifndef FM_SETUP_PAGE_PARTS_H
#define FM_SETUP_PAGE_PARTS_H

#include "fm_menu.h"
#include "fm_menu_declare.h"
#include "fm_menu_declarations.h"
#include "fm_setup.h"
#include "fujimod_setup_palette.h"
#include "setup_page_sections.h"
#include "Group.h"
#include "focal_components.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include <stdint.h>

#define SETUP_TEXT_HERO 36u
#define SETUP_TEXT_CARD 28u
#define SETUP_TEXT_ROW 30u
#define SETUP_TEXT_DETAIL 23u
#define SETUP_TEXT_DETAIL_LINE 30u
#define SETUP_BAR_HEIGHT 12u

static const Clay_Color SETUP_WHITE = {255, 255, 255, 255};
static const Clay_Color SETUP_BLACK = {0, 0, 0, 255};
static const Clay_Color SETUP_PROGRESS = {15, 127, 240, 255};
static const Clay_Color SETUP_TRACK = {62, 62, 66, 255};
#define SETUP_WARNING (Focal_theme()->error_text)

/* The menu draws the rows of its pages in the theme's first accent; the
 * views' focus stripes, buttons and checks match them. */
#define SETUP_ACCENT FOCAL_ACCENT_BLUE

#ifdef XPP_TARGET
#define SETUP_AUTOMATIC_NOTE "Boot FujiMod when the SD card has a matching FFAUTO.BIN."
#else
#define SETUP_AUTOMATIC_NOTE "Boot FM_EXR2.BIN if present on the SD card."
#endif

/* A page's groups: a column with the room pages keep above and below
 * them. */
#define SETUP_PAGE(name) \
    CLAY(FOCAL_ID(name), { \
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}, \
                   .layoutDirection = CLAY_TOP_TO_BOTTOM, \
                   .padding = {0, 0, 12, 28}}, \
    })

/* A card in a group: padded content under the group's hairline. */
#define SETUP_CARD(name, pad_top, pad_bottom) \
    CLAY(FOCAL_ID(name), { \
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}, \
                   .layoutDirection = CLAY_TOP_TO_BOTTOM, \
                   .padding = {Focal_theme()->group.padding_left, \
                               Focal_theme()->group.padding_right, (pad_top), (pad_bottom)}}, \
        .border = {.color = Focal_theme()->group.hairline, .width = {.top = 1}}, \
    })

/* Room that pushes what follows to the end of its row. */
#define SETUP_SPACER(name) \
    CLAY(FOCAL_ID(name), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}}}) {}

/* ---- Text ---- */

/* A bounded string builder for formatted labels. */
struct FM_SetupPage_Line {
    char text[192];
    unsigned int used;
};

void FM_SetupPage_put(struct FM_SetupPage_Line *line, const char *text);
void FM_SetupPage_putUint(struct FM_SetupPage_Line *line, uint32_t value);
/* Tenths of a MiB, rounded: "2.9". */
void FM_SetupPage_putMib(struct FM_SetupPage_Line *line, uint64_t bytes);
/* How long ago `minutes` was: "3 weeks ago", "just now". */
void FM_SetupPage_putAgo(struct FM_SetupPage_Line *line, uint32_t minutes);
/* "61 / 128 MiB": a running backup's blocks, eight to a MiB. */
void FM_SetupPage_putBackupAmount(struct FM_SetupPage_Line *line, const struct FM_SetupState *s);

/* `text` copied for this layout pass; empty for null or empty text. */
Clay_String FM_SetupPage_copy(const char *text);
void FM_SetupPage_styled(const char *value, unsigned int size, Clay_Color color, uint16_t font);
void FM_SetupPage_text(const char *value, unsigned int size, Clay_Color color);
void FM_SetupPage_paragraph(const char *value, unsigned int size, unsigned int line_height,
                            Clay_Color color);

/* ---- Pieces ---- */

/* The baseline of a release line of `size` type, from the line's top. */
unsigned int FM_SetupPage_releaseBaseline(unsigned int size);
/* Text of `size` whose baseline lies `baseline` below its line's top. */
void FM_SetupPage_onBaseline(const char *value, unsigned int size, Clay_Color color,
                             unsigned int baseline);
/* The wordmark and a version, "FujiMod 0.0.3", on one baseline. */
void FM_SetupPage_release(const char *version, unsigned int size);
void FM_SetupPage_progress(float fraction, Clay_Color fill);
/* "Hold [Fn] + [dial] while switching power on." */
void FM_SetupPage_bootInstructions(Clay_Color color);
/* The failed job's own sentence, under the page it failed on. */
void FM_SetupPage_failureCard(const struct FM_SetupError *error);
/* The bytes of the release still to download, and those of them already
 * on the SD card. */
uint64_t FM_SetupPage_bytesToDownload(const struct FM_SetupState *s, uint64_t *done);
/* The place in the list of the network the camera joined, is joining or
 * failed to join; -1 when the list has none. */
int FM_SetupPage_currentNetwork(const struct FM_SetupState *s);

/* A node as a group row: `props` with the node's focus and status. */
void FM_SetupPage_row(const struct FM_MenuView *view, struct Focal_GroupRowProps props);
/* A node as a full-width accent button, as the X100VI draws them: its
 * label, then `value` when it has one. */
void FM_SetupPage_button(const struct FM_MenuView *view, const char *value);
/* Place `child` in a group of its own, unless it is hidden. */
void FM_SetupPage_slotGroup(FM_MenuId child);
/* The boot mode BOOT SETUP asks about before writing the internal flash;
 * FM_SETUP_BOOT_UNKNOWN when it asks nothing. Answering clears it, and OK
 * starts FM_Setup_setBoot. */
enum FM_SetupBoot FM_SetupPage_bootQuestion(void);
void FM_SetupPage_answerBoot(int accepted);
/* What BOOT SETUP asks about a boot block no attempt wrote: TRY AGAIN or
 * GIVE UP, then whether to give up. Accepting the first tries again and the
 * second gives the kept bytes up; anything else on the first asks the
 * second, and on the second asks the first again. */
enum FM_SetupPage_Unwritten {
    FM_SETUP_PAGE_WRITTEN, FM_SETUP_PAGE_TRY_AGAIN, FM_SETUP_PAGE_GIVE_UP
};
enum FM_SetupPage_Unwritten FM_SetupPage_unwritten(void);
void FM_SetupPage_answerUnwritten(int accepted);
/* A view's own way back (a back marker, a tap beside an editor's options)
 * leaves what it shows with FM_Menu_back(): the window an editor draws, or
 * the page it belongs to. */

/* ---- Colors ---- */

Clay_Color FM_SetupPage_rgb(struct FM_Rgb color);
/* The color option `key` of color setting `action` stands for: a swatch,
 * or BACKGROUND COLOR's GRAY, BLACK, hues and muted hues in that order. */
Clay_Color FM_SetupPage_choiceColor(FM_ActionId action, uint32_t key);
/* An option's tappable cell in a color editor. */
Clay_ElementId FM_SetupPage_choiceID(uint32_t scope, uint32_t key);
Clay_BorderElementConfig FM_SetupPage_choiceBorder(int focused);

struct SetupColorEditorProps {
    FM_ActionId action;
    /* The options as cells, each under FM_SetupPage_choiceID. */
    void (*draw)(FM_ActionId action, uint32_t scope, uint32_t cursor, uint32_t current);
    /* The option `columns` and `rows` from `cursor`, stopping at the edges. */
    uint32_t (*move)(uint32_t cursor, int columns, int rows);
    /* The options' height in the window the menu presents over the row; 0
     * fits them. The window's width is the row's. */
    Clay_Dimensions size;
    unsigned char count;
};

/* A color setting's editor: its options on a panel, moved through with
 * the keys and applied with MENU/OK or a tap. */
void SetupColorEditor(struct SetupColorEditorProps props);

#endif
