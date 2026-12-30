/* HDMI OUTPUT in SET-UP: LIVE VIEW shows on HDMI what the rear screen shows,
 * in shooting, menus and playback; PLAYBACK ONLY is stock. The choice holds
 * for the next HDMI connection: disconnect HDMI before changing it. */
#include "fm_action_declare.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_menu_declare.h"
#include "fm_screen_mirror.h"
#include "fm_settings_hdmi.h"
#include "x70_settings.h"

FM_FEATURE("HDMI OUTPUT");

static const struct FM_ActionChoiceDeclaration behavior_choices[] = {
    {"PLAYBACK ONLY", 0}, {"LIVE VIEW", 1},
};
volatile int hdmi_rec_behavior_choice = 1;

/* A hidden HDMI OUTPUT is stock's. */
static void follow(void)
{
    FM_Screen_followPanel(hdmi_rec_behavior_choice == 1 && !FM_FEATURE_HIDDEN());
}
FM_ON(FM_BootSettings, follow);
/* Showing or hiding HDMI OUTPUT starts or stops following, as a choice does. */
FM_ON(FM_FeaturesChanged, follow);

static int settings_decode(const char *text, int length)
{
    int behavior;
    if (!FM_HdmiBehaviorDecode(text, (size_t)length, &behavior)) return -22;
    hdmi_rec_behavior_choice = behavior;
    follow();
    return 1;
}
static int settings_encode(struct x70_json_writer *writer)
{
    return FM_HdmiBehaviorEncode(hdmi_rec_behavior_choice, writer);
}
char hdmi_rec_settings_buffer[512];
FM_NATIVE_SETTINGS_SECTION(hdmi_rec_settings, WHEN_READY, "hdmi",
                           settings_decode, settings_encode,
                           hdmi_rec_settings_buffer, sizeof hdmi_rec_settings_buffer, 0);

static void behavior_changed(uint32_t item, int value)
{
    (void)item;
    (void)value;
    follow();
}
FM_ACTION(hdmi_rec_behavior, .label = "HDMI OUTPUT", .value = &hdmi_rec_behavior_choice,
          FM_CHOICES(behavior_choices), .changed = behavior_changed,
          .settings = &hdmi_rec_settings);
FM_MENU(hdmi_rec_behavior, VALUE(hdmi_rec_behavior));
FM_MENU_ATTACH(hdmi_rec_behavior, IN(setup));
