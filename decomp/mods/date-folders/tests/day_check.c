/* The characters of a day, and the dates that give none. */
#include "../day.h"
#include <assert.h>
#include <string.h>

static const char *characters(unsigned int year, unsigned int month, unsigned int day)
{
    static char text[FM_PICTURE_FOLDER_CHARACTERS + 1];
    const struct FM_CalendarTime time = {(uint16_t)year, (uint8_t)month, (uint8_t)day, 23, 59, 59};
    memset(text, 0, sizeof text);
    return FM_DateFolders_characters(&time, text) ? text : "";
}

int main(void)
{
    assert(!strcmp("_1022", characters(2026, 10, 22)));
    assert(!strcmp("_0101", characters(2000, 1, 1)));
    assert(!strcmp("_1231", characters(2099, 12, 31)));
    assert(!strcmp("_0229", characters(2028, 2, 29)));
    assert(!strcmp("", characters(2027, 2, 29)));
    assert(!strcmp("", characters(2027, 4, 31)));
    assert(!strcmp("", characters(2027, 0, 1)));
    assert(!strcmp("", characters(2027, 13, 1)));
    assert(!strcmp("", characters(2027, 1, 0)));
    assert(!strcmp("", characters(1999, 1, 1)));
    return 0;
}
