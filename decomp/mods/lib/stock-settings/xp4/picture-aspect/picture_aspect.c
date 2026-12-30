/* IMAGE SIZE as a size-only setting on the X-T3 5.11 and the X-Pro3 2.00, as on EXR II, where
 * the aspect is chosen apart from it (../../exr2/picture-aspect). The stock pixel table (20-byte
 * rows: key, size at +4, aspect at +5; X-T3 0x13c7950, 15 rows; X-Pro3 0x1419138, 24 rows) joins
 * both: INPUT eaPixel and eAspect are set from one row. The keys, the property (X-T3 0x2d5, X-Pro3
 * 0x3b9) and the INPUT offsets differ by body (fm_xp4_image_size.h, the target header).
 *
 * Lists: the I.Q. page and MY MENU, the Q list and the Fn chooser show only the 3:2 rows L, M and
 * S (X-T3 keys 1, 5, 9; X-Pro3 1, 8, 15) and, while SPORTS FINDER MODE is on, the 1.25x size's 3:2
 * row (X-T3 12, X-Pro3 21); lib/menu-stock-choices/image-size-xt3 (size_only.c) hides the others. Their
 * pictograms and texts stay stock. Every stock reader asks setp_effective_get, which finds the row
 * of the live size and aspect; its IMAGE SIZE case (live path) is told the aspect is 3:2, so it
 * always shows one of the kept rows.
 *
 * Apply: the pixel row apply (setp_apply_row, the IMAGE SIZE case) sets size and aspect from the picked
 * row; here it sets the aspect the camera has (or the one native_select forces), so a size
 * never changes the aspect, as on EXR II. Its tail still stores
 * both into the settings bank.
 *
 * Native aspect: native_select applies the row of the current size and the wanted aspect
 * through the stock apply (past every menu hook), the routine a stock IMAGE SIZE row runs for a
 * size and aspect at once. */
#include "../../include/fm_stock_picture_aspect.h"
#include "x70mod.h"
#include "fm_hook.h"
#include "fm_xp4_image_size.h"
#include "target/fm_picture_aspect_provider.h"

/* Target symbols: INPUT eaPixel (0 L, 1 M, 2 S, 3 the 1.25x size) and eAspect bytes, the UI mode
 * (3 REC), and stock's row availability check. */
extern volatile unsigned char input_pixel, input_aspect, ui_mode;
extern unsigned int setp_check_dependencies(unsigned int kind, unsigned int property, unsigned int key);
extern void ui_input_set_aspect(unsigned int aspect);
extern char setp_effective_get_pixel[], setp_apply_pixel_set[];

enum {
    IMAGE_SIZE_PROPERTY = XP4_IMAGE_SIZE_PROPERTY, UI_REC = 3, DEPENDENCY_ROW = 1,
    NATIVE_FIRST = 1, NATIVE_LAST = 3, SIZES = 4,
    /* ldrb r3, [r3, #eAspect] (the live aspect: X-T3 #0x6a, X-Pro3 #0x70) and mov r3, #1 (3:2) */
    LOAD_ASPECT = 0xe5d33000u | XP4_INPUT_ASPECT_OFFSET, ASSUME_3_2 = 0xe3a03001u
};

/* The live path of setp_effective_get's IMAGE SIZE case looks the row up with 3:2. */
FM_HOOK_CODE_WORD((unsigned int)setp_effective_get_pixel + 0x24, ASSUME_3_2, LOAD_ASPECT);

/* The aspect the stock row apply sets: forced (1..3) while native_select runs, else the
 * camera's own, unless the row's or the camera's is no native aspect. */
static volatile unsigned int forced_aspect;

void image_size_row_aspect(unsigned int row_aspect)
{
    unsigned int aspect = forced_aspect ? forced_aspect : input_aspect;
    if (row_aspect < NATIVE_FIRST || row_aspect > NATIVE_LAST || aspect < NATIVE_FIRST || aspect > NATIVE_LAST)
        aspect = row_aspect;
    ui_input_set_aspect(aspect);
}

FM_HOOK_BL((unsigned int)setp_apply_pixel_set + 0x1c, image_size_row_aspect);

#ifdef XP4_ASPECT_PUBLISH
/* Stock's REC parameter publish (input settings to the shooting task) and its refusal test. The row apply only stores
 * the aspect: stock's menu publishes after an apply, the Focal page does so for a stock row and not for a mod's, and
 * without it the next photo keeps the old aspect. */
extern int rec_setparam(void), rec_setparam_blocked(void);
#endif

void setp_apply_row_hook_stock(void);
typedef unsigned int setp_apply_row_fn(unsigned int, unsigned int);

/* Sets the camera's native aspect (1 3:2, 2 16:9, 3 1:1) through the stock IMAGE SIZE row apply,
 * with the current size, when the camera is in REC and the stock row is available; otherwise
 * nothing changes. */
static void native_select(unsigned int native)
{
    unsigned int key;
    if (ui_mode != UI_REC || native == input_aspect || native < NATIVE_FIRST || native > NATIVE_LAST ||
        input_aspect < NATIVE_FIRST || input_aspect > NATIVE_LAST || input_pixel >= SIZES)
        return;
    key = XP4_IMAGE_SIZE_KEY(input_pixel, native);
    if (!setp_check_dependencies(DEPENDENCY_ROW, IMAGE_SIZE_PROPERTY, key)) return;
    forced_aspect = native;
    FM_ENTRY_ARGS_STOCK(setp_apply_row_hook, setp_apply_row_fn)(IMAGE_SIZE_PROPERTY, key);
    forced_aspect = 0;
#ifdef XP4_ASPECT_PUBLISH
    if (!rec_setparam_blocked()) (void)rec_setparam();
#endif
}

/* A movie is recorded in its own shape, so its menu has no still aspect to choose. */
bool FM_StockPictureAspect_offered(void) { return FM_PictureShape_inStillMenu(); }

enum FM_StockAspectHolder FM_StockPictureAspect_holder(uint16_t width, uint16_t height)
{
    (void)width; (void)height;
    return FM_StockAspectHolder_SELECTION;
}

bool FM_StockPictureAspect_set(uint16_t width, uint16_t height)
{
    native_select(FM_PictureAspect_native((struct FM_PictureAspect){width, height}));
    return true;
}
