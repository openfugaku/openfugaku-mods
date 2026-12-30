/* A folder for each day, 101_1022, on the bodies whose clock and folder names are services. The other bodies still
 * build date_folders.c, xp4/ or xpp/. */
#include "day.h"
#include "fm_action_declare.h"
#include "fm_calendar.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_menu.h"
#include "fm_menu_declare.h"
#include "fm_picture_naming.h"
#include "x70_save_data.h"

FM_FEATURE("DATE FOLDERS");

static const struct FM_ActionChoiceDeclaration off_on[] = {
    {"OFF", 0, 0, "off"},
    {"ON", 1, 0, "on"},
};
FM_ACTION(date_folders, .label = "DATE FOLDERS", .value = &save_data_date_folders,
          FM_CHOICES(off_on), .settings = &save_data_settings);
FM_MENU(date_folders, VALUE(date_folders));
FM_MENU_ATTACH(date_folders, IN(fujimod_page), ORDER(42));

static bool today(char characters[FM_PICTURE_FOLDER_CHARACTERS])
{
    struct FM_CalendarTime now;
    return !FM_FEATURE_HIDDEN() && save_data_date_folders && FM_Calendar_isSet() && FM_Calendar_read(&now) &&
           FM_DateFolders_characters(&now, characters);
}

static void start(void)
{
    FM_PictureNaming_supplyFolder(today);
}
FM_ON(FM_BootScreenOn, start);
