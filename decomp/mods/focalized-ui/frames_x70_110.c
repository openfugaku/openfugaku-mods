/* X70 1.10 frame screens: PLAYBACK MENU > ERASE > FRAME and SELECTED FRAMES
 * share the marking screen; PROTECT > FRAME protects at once
 * (rows_x70_110.c). SELECT is the confirm part of stock's frame selection
 * legend; the counts, DONE and UNPROTECT have no stock caption. */
#include "frames.h"
#include "menu_frames.h"
#include "resources.h"
#include "direct_actions.h"
#include "fm_stock_menu_native.h"
#include "rows_x70_110.h"
#include "../lib/menu/include/x70_menu.h"

const struct Focalized_Frames Focalized_eraseFrame_x70_110 = {
    .mode = FOCALIZED_FRAMES_ERASE, .title = FOCALIZED_RESOURCE_ERASE_TITLE,
    .title_suffix = "FRAME",
    .badge = FOCALIZED_RESOURCE_PROTECT_TITLE,
    .ok = {FOCAL_FOOTER_GLYPH_CONFIRM, FOCALIZED_RESOURCE_SELECT_FRAMES_KEYS, 0},
    .back = {FOCAL_FOOTER_GLYPH_CANCEL, 0, "DONE"},
    .back_marked = {FOCAL_FOOTER_GLYPH_CANCEL, 0, "ERASE %u FRAMES"},
    .back_one = {FOCAL_FOOTER_GLYPH_CANCEL, 0, "ERASE 1 FRAME"},
    .question_title = FOCALIZED_RESOURCE_ERASE_TITLE,
    .question_marked = "ERASE %u FRAMES OK?",
    .question_one = "ERASE 1 FRAME OK?",
    .accept = FOCALIZED_RESOURCE_CONFIRM_ACCEPT, .cancel = FOCALIZED_RESOURCE_CONFIRM_CANCEL,
};

const struct Focalized_Frames Focalized_eraseSelectedFrames_x70_110 = {
    .mode = FOCALIZED_FRAMES_ERASE, .title = FOCALIZED_RESOURCE_ERASE_TITLE,
    .title_suffix = "SELECTED FRAMES",
    .badge = FOCALIZED_RESOURCE_PROTECT_TITLE,
    .ok = {FOCAL_FOOTER_GLYPH_CONFIRM, FOCALIZED_RESOURCE_SELECT_FRAMES_KEYS, 0},
    .back = {FOCAL_FOOTER_GLYPH_CANCEL, 0, "DONE"},
    .back_marked = {FOCAL_FOOTER_GLYPH_CANCEL, 0, "ERASE %u FRAMES"},
    .back_one = {FOCAL_FOOTER_GLYPH_CANCEL, 0, "ERASE 1 FRAME"},
    .question_title = FOCALIZED_RESOURCE_ERASE_TITLE,
    .question_marked = "ERASE %u FRAMES OK?",
    .question_one = "ERASE 1 FRAME OK?",
    .accept = FOCALIZED_RESOURCE_CONFIRM_ACCEPT, .cancel = FOCALIZED_RESOURCE_CONFIRM_CANCEL,
};

const struct Focalized_Frames Focalized_protectFrame_x70_110 = {
    .mode = FOCALIZED_FRAMES_PROTECT, .title = FOCALIZED_RESOURCE_PROTECT_TITLE,
    .badge = FOCALIZED_RESOURCE_PROTECT_TITLE,
    .ok = {FOCAL_FOOTER_GLYPH_CONFIRM, 0, "PROTECT"},
    .ok_protected = {FOCAL_FOOTER_GLYPH_CONFIRM, 0, "UNPROTECT"},
    .back = {FOCAL_FOOTER_GLYPH_CANCEL, 0, "DONE"},
};

int Focalized_menuFrames(FM_MenuId row, const struct Focalized_Frames **frames)
{
    const struct x70_menu_node *parent = 0;
    const struct Focalized_RowDeclaration *declaration;
    unsigned int raw;
    if (!frames) return 0;
    *frames = 0;
    if (!FM_StockMenu_nativeRow(row, &parent, &raw) || !parent || !parent->children_18) return 0;
    declaration = Focalized_RowDeclaration_x70_110(parent, parent->children_18[raw].node,
                                                   (int)parent->children_18[raw].key);
    if (!declaration || !declaration->frames) return 0;
    *frames = declaration->frames;
    return 1;
}

int Focalized_menuFramesRead(struct Focalized_PlaybackFrames *out)
{
    return Focalized_directFramesRead(out);
}

void Focalized_menuFramesMove(unsigned int index, unsigned int shown, unsigned int count)
{
    unsigned int forward;
    if (!count || index >= count) return;
    forward = (index + count - shown % count) % count;
    (void)Focalized_DirectFrame(forward <= count - forward ?
        FOCALIZED_DIRECT_FRAME_NEXT : FOCALIZED_DIRECT_FRAME_PREVIOUS);
}

void Focalized_menuFramesMark(const struct Focalized_Frames *frames, int marked)
{
    (void)Focalized_DirectFrame(!marked ||
        (frames && frames->mode == FOCALIZED_FRAMES_PROTECT) ?
        FOCALIZED_DIRECT_FRAME_PROTECT : FOCALIZED_DIRECT_FRAME_ERASE);
}

int Focalized_menuFramesProgress(void)
{
    return Focalized_DirectFrame_progress();
}
