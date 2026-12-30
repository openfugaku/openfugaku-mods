#pragma once
/* The name of a day's folder. */
#include <stdbool.h>

#include "fm_calendar.h"
#include "fm_picture_naming.h"

/* _1022 for October 22; false for a date that does not exist. */
bool FM_DateFolders_characters(const struct FM_CalendarTime *time, char characters[FM_PICTURE_FOLDER_CHARACTERS]);
