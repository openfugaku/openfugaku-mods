/* The one note (fm_screen_note.h) on X-Processor Pro and 4: painted into
 * every drawing (../no_retention.c keeps no pixels, so nothing is released). */
#include "x70mod.h"
#include "fm_screen_note.h"
#include "x70_menu.h"
#include "x70_screen_cache.h"
#include "x70_screen_overlay.h"
#ifdef XPP_TARGET
/* The selected XPP target map resolves the same mode byte used by lib/settings. */
extern volatile unsigned char ui_mode;
#define NATIVE_MODE() ((int)ui_mode)
#else
#include "native_state_target.h"
#define NATIVE_MODE() FUJIMOD_NATIVE_MODE()
#endif

/* The open flag of the menu state block (target symbol menu_open), set while
 * a menu, chooser or popup is open, as lib/settings' idle gate reads it. */
extern volatile unsigned char menu_open;

#define UI_MODE_REC 3
#define UI_MODE_PLAY 4

X70_SHARED static struct x70_screen_cache note_shown_cache, note_kept_cache;
static FM_ScreenNoteChooser chooser;

static enum FM_ScreenNoteOver shown_under(void)
{
    int mode = NATIVE_MODE();
    if (mode == UI_MODE_PLAY) return FM_SCREEN_NOTE_OVER_PLAYBACK;
    return mode == UI_MODE_REC && !menu_open ? FM_SCREEN_NOTE_OVER_SHOOTING : FM_SCREEN_NOTE_OVER_MENU;
}

static void draw_note(void)
{
    const struct FM_ScreenNote *note = chooser(shown_under());
    if (note)
        x70_screen_cache_present(note->keep == FM_SCREEN_NOTE_ALWAYS ? &note_kept_cache : &note_shown_cache, 1,
                                 note->x, note->y, note->width, note->height, note->paint);
}

void FM_ScreenNote_start(FM_ScreenNoteChooser choose)
{
    chooser = choose;
    note_shown_cache.storage = &x70_screen_cache_object_storage;
    note_kept_cache.storage = &x70_screen_cache_object_storage;
    x70_screen_overlay_register(draw_note);
}

void FM_ScreenNote_changed(void) { x70_menu_redraw(); }
void FM_ScreenNote_chosen(void) { x70_menu_redraw(); }

/* The X-Processor 4 reports every part stock draws in the help bar: a screen
 * with none there has its left end clear, where the menu pages put BACK EXIT
 * at the right. The X-Processor Pro tracks no hints (lib/menu/xpp/footer_hints.c)
 * and draws them at the left. */
enum FM_ScreenHelpBar FM_ScreenNote_helpBar(int *left, int *right)
{
    if (x70_menu_footer_hints(left, right)) return FM_SCREEN_HELP_BAR_HINTS;
#if defined(XP4_TARGET)
    return FM_SCREEN_HELP_BAR_CLEAR_LEFT;
#else
    return FM_SCREEN_HELP_BAR_CLEAR_RIGHT;
#endif
}

unsigned int FM_ScreenNote_rendering(void) { return x70_screen_cache_mode; }
void FM_ScreenNote_setRendering(unsigned int rendering) { x70_screen_cache_mode = rendering; }
