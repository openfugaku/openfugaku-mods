#include "path.h"

int raw_crop_split(const char *path, char *folder, int folder_capacity, char *name)
{
    unsigned int length = 0, first = 0, slash = 0, index;
    while (length < 40 && path[length]) ++length;
    /* 8-character number, ".RAF" and a folder with a separator. */
    if (length < 17 || length > 39) return 0;
    if (path[1] == ':') first = 3;
    for (index = first; index < length; ++index)
        if (path[index] == '\\') slash = index;
    if (!slash || slash + 13 != length || slash - first < 3 ||
        slash - first + 1 > (unsigned int)folder_capacity) return 0;
    if (path[slash + 9] != '.' || path[slash + 10] != 'R' || path[slash + 11] != 'A' ||
        path[slash + 12] != 'F') return 0;
    if (path[slash + 1] != 'D' || path[slash + 2] != 'S' || path[slash + 3] != 'C' ||
        path[slash + 4] != 'F') return 0;
    for (index = 0; index < slash - first; ++index) folder[index] = path[first + index];
    folder[slash - first] = 0;
    for (index = 0; index < 8; ++index) name[index] = path[slash + 1 + index];
    name[8] = '.'; name[9] = 'X'; name[10] = 'M'; name[11] = 'P';
    name[12] = 0;
    return 1;
}
