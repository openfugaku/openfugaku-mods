/* Stock's "does this setting have a choice at all" (setp_has_choice: two of its values allowed), asked once a pass.
 *
 * menucom_request asks it again for every value of a setting. Each time stock copies all settings into a block of its own
 * and tries the values in it, some 120,000 instructions: opening Q asked it 239 times and the SHOOTING MENU 356 times, for
 * a few settings, close to half of the page's work (X-T4 2.12, emulator, 2026-12-25). The answer follows the settings
 * alone, so it is kept while one pass reads them: the menu model's (Focalized_xppRowMasksBegin..End) or a frame pass of the
 * toolkit, and dropped at an apply. Outside a pass, and for stock's own menus, stock is asked as before. All of it runs on
 * the stock UI task: menucom_request has one block for its copy. */
#include "x70mod.h"
#include "focal_ui.h"
#include "focal_xpp_menu_model.h"
#include "fm_hook.h"
#include <stdint.h>

enum { KEPT = 32 };
static struct {
    uint32_t frame;
    unsigned int reads, count;
    struct { uint32_t property, answer; } of[KEPT];
} kept;
/* Diagnostics: questions answered from here, and asked of stock inside a pass. */
volatile unsigned int xp4_choice_check_counts[2];

void FM_StockMenu_xp4AnswersForgotten(void) { kept.frame = kept.reads = 0; }

void setp_has_choice_hook_stock(void);

int setp_has_choice_hook(unsigned int *args)
{
    const uint32_t frame = Focal_framePass();
    const unsigned int reads = Focalized_xppRowMasksPass(), property = args[0];
    unsigned int i, answer;
    if (!frame && !reads) return 0;
    if (kept.frame != frame || kept.reads != reads) {
        kept.frame = frame;
        kept.reads = reads;
        kept.count = 0;
    }
    for (i = 0; i < kept.count; ++i)
        if (kept.of[i].property == property) {
            ++xp4_choice_check_counts[0];
            args[0] = kept.of[i].answer;
            return 1;
        }
    ++xp4_choice_check_counts[1];
    answer = FM_ENTRY_ARGS_STOCK(setp_has_choice_hook, unsigned int (unsigned int))(property);
    if (kept.count < KEPT && kept.frame == frame && kept.reads == reads) {
        kept.of[kept.count].property = property;
        kept.of[kept.count++].answer = answer;
    }
    args[0] = answer;
    return 1;
}
FM_ARM32_LONG_ENTRY_ARGS(setp_has_choice, setp_has_choice_hook);
