/* Shared UILIB submission boundary for canvas graphics/native text/help.
 * Internal to lib/menu; not a consumer screen or public x70_menu.h API. */
#ifndef X70_CANVAS_SUBMIT_INTERNAL_H
#define X70_CANVAS_SUBMIT_INTERNAL_H
/* Emit stock objects in menu bank 1. Resource packets must name bank 1;
 * a complete stock scene with its own bank order is not a canvas element.
 * Return value passes through unchanged. No UI/setting/redraw work here. */
typedef int (*x70_canvas_submission_fn)(void *data);
/* Visible live-overlay draw only, outside a graphic slot. Hidden/menu/
 * closing => 0 without callback; NULL emitter or slot nesting => -1.
 * Cached handles appended by the emitter are retired through stock and
 * recreated in submission order; only its bank-1 objects are affected.
 * Saves/restores palette, pane and bank. Once ordered submission starts,
 * the pass reuse flag stays disabled until the outer overlay draw ends. */
/* Foreground screen painters may use the same native text/help submission. */
int x70_menu_foreground_is_drawing(void);
/* The menu is closing: a close is pending, or a rewrite key held. */
int x70_canvas_internal_closing(void);
int x70_canvas_internal_submit(x70_canvas_submission_fn emit, void *data);
#endif
