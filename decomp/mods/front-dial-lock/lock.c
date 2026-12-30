/* FRONT DIAL LOCK: the front command dial turns by accident in the hand.
 * With the row ON, a press of the dial on the shooting display locks it and
 * the next press unlocks it. While locked, its turns are kept from stock and
 * a padlock shows on the shooting display. The lock is saved with the row
 * and comes back after power-off.
 *
 * With the row OFF the dial is stock's, its press included. With the row ON
 * stock's own function of the press is gone on the shooting display. Away
 * from the shooting display (a menu of stock's or ours, the Q menu,
 * playback) the dial is stock's, locked or not. The rear dial is never
 * looked at.
 *
 * The padlock is painted when stock composes the shooting display, and a
 * press of the dial gives stock nothing to draw: the press therefore asks
 * stock to compose once, for whichever display is on, the viewfinder or the
 * rear screen. In the viewfinder's Classic Display the padlock has the color
 * of stock's own indicators there. */
#include "fm_action_declare.h"
#include "fm_choice_setting.h"
#include "fm_features.h"
#include "fm_input.h"
#include "fm_input_keys.h"
#include "fm_menu.h"
#include "fm_menu_declare.h"
#include "fm_screen_rows.h"
#include "fm_screen_sign.h"
#include "fm_stock_display_style.h"
#include "fm_stock_display_image.h"
#include "fm_json.h"
#include <string.h>
#include "x70_icon_raster.h"
#include "x70_icons.h"

FM_FEATURE("FRONT DIAL LOCK");

/* The sign is the project's own padlock (lib/icons' X70_ICON_LOCK), drawn
 * from its paths once at start in the two sizes the displays use, and kept
 * as cells: a cell is on where the padlock covers half of it or more. */
enum { SIZES = 2, SMALL = 24, LARGE = 30, COVERED = 128 };
static struct x70_icon_raster raster;
static unsigned char coverage[(LARGE + 2) * (LARGE + 2)];
static uint32_t padlock_rows[SIZES][LARGE];
static struct FM_ScreenSign padlock[SIZES];

static void rasterize(unsigned int index, unsigned int size)
{
    const struct x70_icon_definition *icon = 0;
    for (unsigned int i = 0; i < x70_icon_definition_count; ++i)
        if (x70_icon_definitions[i].id == X70_ICON_LOCK)
            icon = &x70_icon_definitions[i];
    memset(coverage, 0, sizeof coverage);
    if (!icon || x70_icon_rasterize(&raster, icon, size, size, 0, coverage))
        return;
    /* The rasterizer's cell has a border of one pixel around the icon. */
    for (unsigned int y = 0; y < size; ++y) {
        uint32_t cells = 0;
        for (unsigned int x = 0; x < size; ++x)
            if (coverage[(y + 1u) * (size + 2u) + x + 1u] >= COVERED)
                cells |= 1u << (size - 1u - x);
        padlock_rows[index][y] = cells;
    }
    padlock[index] = (struct FM_ScreenSign){(uint8_t)size, (uint8_t)size, padlock_rows[index]};
}

enum {
    WHITE = 0xffffffffu,
    SHADE = 0x000000b0u,
    /* Right of stock's bottom row, whose last readouts are the sensitivity
     * and the battery: so many thousandths of the display's width from its
     * left edge and of its height from its bottom edge. */
    LEFT_PER_MILLE = 880,
    BOTTOM_PER_MILLE = 20,
};

static const struct FM_ActionChoiceDeclaration off_on[] = {
    {"OFF", 0, 0, "off"},
    {"ON", 1, 0, "on"},
};
/* The row, and whether the dial is locked now. */
volatile int FM_FrontDialLock_choice;
volatile int FM_FrontDialLock_locked;
FM_CHOICE_SETTING(row_setting, "front_dial_lock", FM_FrontDialLock_choice, off_on);
FM_CHOICE_SETTING(locked_setting, "front_dial_locked", FM_FrontDialLock_locked, off_on);
FM_ACTION(front_dial_lock, .label = "FRONT DIAL LOCK", .value = &FM_FrontDialLock_choice,
          FM_CHOICES(off_on), .settings = &row_setting);
FM_MENU(front_dial_lock, VALUE(front_dial_lock));
FM_MENU_ATTACH(front_dial_lock, IN(fujimod_page), ORDER(41));

/* For checks and emulator runs: presses that toggled the lock, turns kept
 * from stock, frames the padlock was painted on, compositions asked of
 * stock, and the padlock's color on the last frame. */
struct FM_FrontDialLockState {
    unsigned int toggles, kept_turns, painted, composes, color;
};
volatile struct FM_FrontDialLockState FM_FrontDialLock_state;

/* What the display shows of the padlock (1: shown) against what it should. */
static struct FM_ScreenSignSync sign;

static int on(void)
{
    return !FM_FEATURE_HIDDEN() && __atomic_load_n(&FM_FrontDialLock_choice, __ATOMIC_RELAXED);
}

/* Stock's shooting display. A menu of ours shown over it is not asked
 * about: its page takes the body's keys ahead of this filter (filters run
 * newest first, and a page registers its own when it starts, after the boot
 * event this one is registered at), and its picture covers the sign. The
 * menu tree's FM_Menu_presenting cannot tell: a menu kept mounted while it
 * is hidden, as the Focal menu is after the steps taken ahead of its first
 * opening, has entered the tree and not left it. */
static int shooting(void)
{
    return FM_Screen_shootingShown();
}

/* Whether the padlock belongs on the shooting display now. */
static unsigned int padlocked(void)
{
    return on() && __atomic_load_n(&FM_FrontDialLock_locked, __ATOMIC_RELAXED);
}

/* On the UI task, at one of the dial's own keys on the shooting display:
 * when the display stock composed last shows the padlock and should not, or
 * the other way round, stock composes once more. Stock's display update, if
 * one is under way, composes at its end by itself. */
static void show(void)
{
    FM_ScreenSign_want(&sign, padlocked());
    if (FM_ScreenSign_stale(&sign))
        FM_FrontDialLock_state.composes += (unsigned int)FM_StockDisplay_imagesCompose();
}

static int filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation;
    enum FM_InputKey key = FM_Input_keyRole(code);
    if (key != FM_InputKey_FRONT_DIAL_PUSH && key != FM_InputKey_FRONT_DIAL_LEFT &&
        key != FM_InputKey_FRONT_DIAL_RIGHT)
        return 0;
    if (!on() || !shooting())
        return 0;
    if (key == FM_InputKey_FRONT_DIAL_PUSH) {
        /* The press toggles; the input part keeps its repeats and its
         * release from stock with it. */
        if (phase == FM_INPUT_KEY_PRESS) {
            __atomic_store_n(&FM_FrontDialLock_locked,
                             !__atomic_load_n(&FM_FrontDialLock_locked, __ATOMIC_RELAXED),
                             __ATOMIC_RELAXED);
            ++FM_FrontDialLock_state.toggles;
            FM_NativeSettingsRequestSave(&locked_setting, 0);
            show();
        }
        return 1;
    }
    if (!__atomic_load_n(&FM_FrontDialLock_locked, __ATOMIC_RELAXED))
        return 0;
    ++FM_FrontDialLock_state.kept_turns;
    /* A kept turn is when the padlock is looked for: should the press's
     * request have come to nothing, it is asked again here. */
    show();
    return 1;
}

static void init(void)
{
    rasterize(0, SMALL);
    rasterize(1, LARGE);
    (void)FM_Input_keyFilterRegister(filter);
}
FM_ON(FM_BootScreenOn, init);

/* The display task serializes frame callbacks. Keep the place off its stack. */
static struct FM_ScreenSignPlace place;

static unsigned int row(void *self, unsigned int y, struct osd_rle_span *spans)
{
    return FM_ScreenSign_row(self, y, spans);
}

static void draw(const struct FM_ScreenShootingSigns *signs)
{
    const struct FM_ScreenShootingOverlay *frame = signs->frame;
    if (!padlocked()) {
        FM_ScreenSign_showed(&sign, 0);
        return;
    }
    const struct FM_ScreenSign *shape = &padlock[frame->height >= 720];
    struct FM_StockDisplayColor style = {0, 0, 0};
    int styled = FM_StockDisplay_styleColor(&style);
    place.sign = shape;
    place.scale = 1;
    place.color = FM_ScreenSign_color(WHITE, styled, style.red, style.green, style.blue);
    place.edge = SHADE;
    place.left = (int)(frame->width * LEFT_PER_MILLE / 1000u);
    place.top = (int)frame->height - (int)(frame->height * BOTTOM_PER_MILLE / 1000u) -
                (int)shape->height - 1;
    /* Told also for a padlock that cannot be drawn: asking again would not
     * draw it either. */
    FM_ScreenSign_showed(&sign, 1);
    if (!FM_ScreenSign_valid(&place))
        return;
    frame->paint(frame->surface, row, &place, 1);
    ++FM_FrontDialLock_state.painted;
    FM_FrontDialLock_state.color = place.color;
}
FM_ON(FM_ScreenShootingSigns, draw);
