/* Host check for the capture-name split: the folder lib/cardio takes and the
 * sidecar name, from the name stock appends ".RAF" to. */
#include "path.h"
#include <stdio.h>
#include <string.h>

static int failures;

static void agrees(const char *path, const char *folder, const char *name)
{
    char got_folder[40], got_name[13];
    if (!raw_crop_split(path, got_folder, sizeof got_folder, got_name)) {
        printf("refused %s\n", path);
        ++failures;
    } else if (strcmp(got_folder, folder) || strcmp(got_name, name)) {
        printf("%s: %s / %s, wanted %s / %s\n", path, got_folder, got_name, folder, name);
        ++failures;
    }
}

static void refuses(const char *path)
{
    char folder[40], name[13];
    if (raw_crop_split(path, folder, sizeof folder, name)) {
        printf("accepted %s\n", path);
        ++failures;
    }
}

int main(void)
{
    agrees("X:\\DCIM\\100_FUJI\\DSCF0453.RAF", "DCIM\\100_FUJI", "DSCF0453.XMP");
    agrees("DCIM\\100_FUJI\\DSCF0453.RAF", "DCIM\\100_FUJI", "DSCF0453.XMP");
    /* DATE FOLDERS names the folder by date; the shape is unchanged. */
    agrees("X:\\DCIM\\101_2026\\DSCF0453.RAF", "DCIM\\101_2026", "DSCF0453.XMP");
    refuses("X:\\DCIM\\100_FUJI\\DSCF0453.JPG");
    refuses("X:\\DCIM\\100_FUJI\\DSCF0453.RAF.BAK");
    refuses("X:\\DCIM\\100_FUJI\\DSCF045.RAF");
    refuses("X:\\DCIM\\100_FUJI\\DSCF04534.RAF");
    refuses("DSCF0453.RAF");
    refuses("");
    refuses("X:\\DCIM\\100_FUJI_THAT_IS_TOO_LONG\\DSCF0453.RAF");
    return failures ? 1 : 0;
}
