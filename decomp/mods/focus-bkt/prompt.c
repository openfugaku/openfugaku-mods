/* The guide's screens and a series' frames left on the shooting display:
 * titles in stock's title band, FRAMES and STEP below them in stock's text,
 * and MENU/OK and BACK in stock's key-hint cells. With the focus switch on S
 * or C, FOCUS BKT's warning takes the title band instead: stock has no
 * message for it, and its own focus mode follows the switch only. */
#include "fm_event.h"
#include "fm_camera_state.h"
#include "fm_focus.h"
#include "x70_settings.h"
#include "x70_menu.h"
#include "x70_screen_overlay.h"
#include "x70_text.h"
#include "prompt.h"

/* 640x480 overlay units: the title band ends near y 98; the focus frame
 * starts near y 155. */
#define CENTER_X 320
#define HINT_Y 104
#define NOTE_Y 152
#define PLATE_ALPHA 160

static const char *const prompts[] = {"FOCUS NEAREST, PRESS MENU/OK", "FOCUS FARTHEST, PRESS MENU/OK", "READY, PRESS SHUTTER"};
static const char warning[] = "SET FOCUS MODE TO M";
static volatile int step, left;

/* The prompt or FRAMES LEFT line and the FRAMES and STEP line the last draw
 * queued, for USB readback. */
X70_SHARED char FocusBkt_prompt[32];
X70_SHARED char FocusBkt_plan_text[32];

static char *put_number(char *out, int value)
{
    char digits[12];
    int count = 0;
    do digits[count++] = (char)('0' + value % 10); while ((value /= 10) && count < 11);
    while (count) *out++ = digits[--count];
    return out;
}

/* "FRAMES 26  STEP 5": the series a press would take now. READY shows FRAMES
 * as FRAMES LEFT, the count a series starts from. Empty without a lens position. */
static void plan_text(char *out, int ready)
{
    static const char step_label[] = "  STEP ";
    int frames, step;
    const char *label;
    *out = 0;
    if (!FocusBkt_plan(&frames, &step)) return;
    for (label = ready ? "FRAMES LEFT " : "FRAMES "; *label;) *out++ = *label++;
    out = put_number(out, frames);
    for (label = step_label; *label;) *out++ = *label++;
    *put_number(out, step) = 0;
}

static void draw(void)
{
    int rec = FM_CameraState_mode() == FM_CAMERA_STATE_REC;
    const char *prompt;
    unsigned int i = 0;
    if (left > 0) {
        static const char label[] = "FRAMES LEFT ";
        char text[24], *out = text;
        while (label[i]) *out++ = label[i++];
        *put_number(out, left) = 0;
        if (!rec || !x70_menu_rec_without_active_menu()) return;
        for (i = 0; (FocusBkt_prompt[i] = text[i]); ++i) {}
        (void)x70_text_guidance_title(text);
        return;
    }
    /* Stock redraws the shooting display when the focus switch moves: the guide
     * prompts in manual focus only, and the warning shows otherwise. */
    if (!FM_Focus_isManual()) {
        FocusBkt_prompt[0] = FocusBkt_plan_text[0] = 0;
        if (!FocusBkt_active() || !rec || !x70_menu_rec_without_active_menu()) return;
        while ((FocusBkt_prompt[i] = warning[i])) ++i;
        (void)x70_text_guidance_title(warning);
        return;
    }
    if (step < 1 || !rec || !x70_menu_rec_without_active_menu())
        return;
    prompt = prompts[step - 1];
    while ((FocusBkt_prompt[i] = prompt[i])) ++i;
    (void)x70_text_guidance_title(prompt);
    if (step < 3) (void)x70_text_guidance(X70_TEXT_GUIDANCE_OK, "SET");
    if (step == 1) return;
    /* Every draw recomputes it: stock redraws the shooting display as the
     * ring turns (NOTES.md), so FOCUS FARTHEST's values follow the lens. */
    plan_text(FocusBkt_plan_text, step == 3);
    if (FocusBkt_plan_text[0])
        (void)x70_text_draw(CENTER_X, HINT_Y, FocusBkt_plan_text, X70_TEXT_WHITE, X70_TEXT_BLACK, PLATE_ALPHA,
                            X70_TEXT_CENTER);
    if (step == 3)
        (void)x70_text_draw(CENTER_X, NOTE_Y, "KEEP THE SAME DISTANCE", X70_TEXT_WHITE, X70_TEXT_BLACK,
                            PLATE_ALPHA, X70_TEXT_CENTER);
}

void FocusBkt_showPrompt(int shown)
{
    step = shown;
    if (!shown) FocusBkt_prompt[0] = 0;
    if (shown < 2) FocusBkt_plan_text[0] = 0;
    (void)x70_menu_post(x70_menu_redraw);
}

void FocusBkt_showLeft(int frames)
{
    left = frames;
    if (frames <= 0 && !step) FocusBkt_prompt[0] = 0;
    (void)x70_menu_post(x70_menu_redraw);
}

static void start(void) { (void)x70_screen_overlay_register(draw); }
FM_ON(FM_BootScreenOn, start);
