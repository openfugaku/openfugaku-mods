/* The one note (fm_screen_note.h) on X-Processor II: an overlay of lib/menu
 * whose pixels this library keeps between stock's drawings. */
#include "x70mod.h"
#include "fm_screen_note.h"
#include "native_state_target.h"
#include "x70_compositor.h"
#include "x70_menu.h"
#include "x70_screen_cache.h"
#include "x70_screen_overlay.h"

#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))
#define UI_MODE_REC 3
#define UI_MODE_PLAY 4

/* Zero-filled, so the image builder can spill them out of the primary region;
 * FM_ScreenNote_start sets their storage before it registers the only draw. */
X70_SHARED static struct x70_screen_cache note_shown_cache, note_kept_cache;
X70_SHARED static volatile unsigned int note_wanted, note_busy;
static FM_ScreenNoteChooser chooser;
/* Every row of the image (the link script's bounds). */
extern const struct x70_menu_item __x70_menu_items_start[], __x70_menu_items_end[];

/* The compositor can retain the previous note through the stock frame that
 * withdraws it. Release only after that frame and retry while in use. */
static void note_frame_complete(void)
{
    if (READ(note_wanted) || !(note_shown_cache.allocation[0] || note_shown_cache.allocation[1] || note_shown_cache.count)) return;
    if (__sync_lock_test_and_set(&note_busy, 1)) return;
    if (!READ(note_wanted) && x70_screen_cache_release(&note_shown_cache) == -16)
        x70_compositor_request_render();
    __sync_lock_release(&note_busy);
}

static enum FM_ScreenNoteOver shown_under(void)
{
    int mode = FUJIMOD_NATIVE_MODE();
    if (mode == UI_MODE_PLAY) return FM_SCREEN_NOTE_OVER_PLAYBACK;
    return mode == UI_MODE_REC && !menu_cursor.active_1368 ? FM_SCREEN_NOTE_OVER_SHOOTING : FM_SCREEN_NOTE_OVER_MENU;
}

static void present(struct x70_screen_cache *cache, const struct FM_ScreenNote *note)
{
    x70_screen_cache_present(cache, 1, note->x, note->y, note->width, note->height, note->paint);
}

static void draw_note(void)
{
    const struct FM_ScreenNote *note = chooser(shown_under());
    if (!note || note->keep == FM_SCREEN_NOTE_ALWAYS) {
        WRITE(note_wanted, 0);
        if (note) present(&note_kept_cache, note);
        return;
    }
    WRITE(note_wanted, 1);
    if (__sync_lock_test_and_set(&note_busy, 1)) { x70_menu_redraw(); return; }
    present(&note_shown_cache, note);
    __sync_lock_release(&note_busy);
}

void FM_ScreenNote_start(FM_ScreenNoteChooser choose)
{
    chooser = choose;
    note_shown_cache.storage = &x70_screen_cache_object_storage;
    note_kept_cache.storage = &x70_screen_cache_object_storage;
    x70_screen_overlay_register(draw_note);
    x70_compositor_observe_frame_complete(note_frame_complete);
}

void FM_ScreenNote_changed(void) { x70_menu_redraw(); }

/* lib/menu takes the request for the one row whose option list is open or has
 * just closed onto it. */
void FM_ScreenNote_chosen(void)
{
    const struct x70_menu_item *item;
    for (item = __x70_menu_items_start; item < __x70_menu_items_end; ++item)
        if (x70_menu_redraw_after_choice_close(item)) return;
}

/* A screen without recorded hints (a popup's size and count footer, the
 * WHITE BALANCE pickers' SET/OK/SHIFT bar) draws its bottom row some other
 * way. */
enum FM_ScreenHelpBar FM_ScreenNote_helpBar(int *left, int *right)
{
    return x70_menu_footer_hints(left, right) ? FM_SCREEN_HELP_BAR_HINTS : FM_SCREEN_HELP_BAR_TAKEN;
}

unsigned int FM_ScreenNote_rendering(void) { return x70_screen_cache_mode; }
void FM_ScreenNote_setRendering(unsigned int rendering) { x70_screen_cache_mode = rendering; }
