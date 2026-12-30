/* EYE SENSOR DELAY: the viewfinder takes over only once an eye has stayed at
 * the eye sensor for 0.3 or 0.6 s; the LCD comes back as fast as stock. OFF
 * is stock. */
#include "fm_action_declare.h"
#include "fm_event.h"
#include "fm_input_eye.h"
#include "fm_menu_declare.h"
#include "fm_settings_eye_sensor_delay.h"
#include "x70_settings.h"

volatile int FM_EyeSensorDelay_choice = FM_EYE_SENSOR_DELAY_SHORT;

static unsigned int milliseconds(void)
{
    unsigned int choice = (unsigned int)FM_EyeSensorDelay_choice;
    return (choice < FM_EYE_SENSOR_DELAY_CHOICES ? choice : FM_EYE_SENSOR_DELAY_SHORT) * 300u;
}

static void start(void) { FM_Input_eyeHold(milliseconds); }
FM_ON(FM_BootScreenOn, start);

static int decode(const char *text, int length)
{
    int choice;
    if (!FM_EyeSensorDelayDecode(text, (size_t)length, &choice)) return -22;
    FM_EyeSensorDelay_choice = choice;
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    return FM_EyeSensorDelayEncode(FM_EyeSensorDelay_choice, writer);
}

static char buffer[64];
FM_NATIVE_SETTINGS_SECTION(FM_EyeSensorDelay_settings, WHEN_READY, "eye_sensor_delay",
                           decode, encode, buffer, sizeof buffer, 0);

static const struct FM_ActionChoiceDeclaration choices[] = {
    {"OFF", FM_EYE_SENSOR_DELAY_OFF, 0, "off"},
    {"0.3 SEC", FM_EYE_SENSOR_DELAY_SHORT, 0, "0.3sec"},
    {"0.6 SEC", FM_EYE_SENSOR_DELAY_LONG, 0, "0.6sec"},
};
FM_ACTION(eye_sensor_delay, .label = "EYE SENSOR DELAY", .value = &FM_EyeSensorDelay_choice,
          FM_CHOICES(choices), .settings = &FM_EyeSensorDelay_settings);
FM_MENU(eye_sensor_delay, VALUE(eye_sensor_delay));
FM_MENU_ATTACH(eye_sensor_delay, IN(screen_setup), ORDER(275), SET_UP_RESET);
