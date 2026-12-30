#ifndef FM_FAT_NAME_H
#define FM_FAT_NAME_H

/* Expand the eleven bytes of an 8.3 directory entry with a three-byte suffix. */
static inline void FM_FatName_path(const char name[11], char path[13])
{
    unsigned int index;
    for (index = 0; index < 8 && name[index] != ' '; ++index) path[index] = name[index];
    path[index++] = '.';
    for (unsigned int part = 8; part < 11; ++part) path[index++] = name[part];
    path[index] = 0;
}
#endif
