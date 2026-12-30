/* Whether a saved dev_tools section holds the BUILD OVERLAY choice. The schema's
 * default is OFF, so a missing field and a saved OFF decode alike; a build that
 * starts ON (a community build) tells them apart by the field itself. */
#ifndef BUILD_OVERLAY_SAVED_H
#define BUILD_OVERLAY_SAVED_H

static int overlay_saved(const char *text, int length)
{
    static const char field[] = "\"build_overlay\"";
    int at, i;

    for (at = 0; at + (int)sizeof field - 1 <= length; at++) {
        for (i = 0; field[i] && text[at + i] == field[i]; i++)
            ;
        if (!field[i])
            return 1;
    }
    return 0;
}

#endif
