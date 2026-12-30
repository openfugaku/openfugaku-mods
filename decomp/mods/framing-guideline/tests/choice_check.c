/* The menu, a button and a preview hand the feature an option's value, which is the guide itself and not its place in
 * the list: every choice must read back as chosen, and reach stock's own setting or the added guide it names. */
#include <assert.h>
#include "../menu.c"

volatile int shape_guide = -1;
struct x70_settings_file shape_settings;
static int previewed;

void FM_NativeSettingsRequestSave(struct x70_settings_file *settings, struct FM_NativeSettingsTicket *ticket)
{ (void)settings; (void)ticket; }
void shape_preview_guide(int guide) { previewed = guide; }
void shape_preview_end(void) { previewed = -2; }
void shape_register_feature(enum shape_setting setting, unsigned int feature) { (void)setting; (void)feature; }
#if FM_GUIDE_CHOICE_READ
static enum FM_FramingGuide saved = FM_GUIDE_GRID_9;
enum FM_FramingGuide FM_GuideChoice_saved(void) { return saved; }
void shape_register_stock_guide(const struct shape_stock_guide *guide) { (void)guide; }
#endif
#if FM_GUIDE_CHOICE_COMMIT
bool FM_GuideChoice_commit(enum FM_FramingGuide guide) { saved = guide; return true; }
#endif
#if FM_GUIDE_CHOICE_SWITCH
static bool shown = true;
bool FM_GuideChoice_shown(void) { return shown; }
void FM_GuideChoice_show(bool show) { shown = show; }
void FM_GuideChoice_restore(enum FM_FramingGuide guide) { saved = guide; }
#endif

static void check_choices(const struct FM_ActionDecl *action)
{
    int index;
    assert(action->choices == guides && action->choice_count > 1);
    for (index = 0; index < action->choice_count; ++index) {
        const int guide = action->choices[index].value;
        assert(action->write(0, guide) == FM_Result_DONE);
        assert(action->read(0) == guide);
        if (guide >= SHAPE_GUIDE_FIRST) assert(shape_guide == guide);
#if FM_GUIDE_CHOICE_COMMIT
        if (guide == FM_STOCK_DISPLAY_GUIDE_GRID_9) assert(saved == FM_GUIDE_GRID_9 && shape_guide < 0);
        if (guide == FM_STOCK_DISPLAY_GUIDE_GRID_24) assert(saved == FM_GUIDE_GRID_24);
        if (guide == FM_STOCK_DISPLAY_GUIDE_HD_FRAMING) assert(saved == FM_GUIDE_HD_FRAMING);
#endif
    }
}

int main(void)
{
    int index;
    check_choices(&FM_actionDecl_shape_guideline);
    check_choices(&FM_actionDecl_next_framing_guideline);
    for (index = 0; index < FM_actionDecl_shape_guideline.choice_count; ++index) {
        const int guide = FM_actionDecl_shape_guideline.choices[index].value;
        assert(FM_actionDecl_shape_guideline.preview(0, guide) == FM_Result_DONE && previewed == guide);
    }
    return 0;
}
