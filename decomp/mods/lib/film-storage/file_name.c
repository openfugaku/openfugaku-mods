/* The file name of a film document: its number and up to five characters of its name. */
#include <string.h>
#include "fm_film_document.h"

static char upper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

int FM_FilmDocument_id(const char *name)
{
    int length = (int)strlen(name), id, i;
    if (length < 7 || length > 12) return -1;
    for (i = 0; i < 3; i++)
        if (name[i] < '0' || name[i] > '9') return -1;
    id = (name[0] - '0') * 100 + (name[1] - '0') * 10 + name[2] - '0';
    name += length - 4;
    if (name[0] != '.' || upper(name[1]) != 'J' || upper(name[2]) != 'S' || (upper(name[3]) != 'N' && upper(name[3]) != 'O'))
        return -1;
    return id >= FILM_USER_FIRST && id <= FILM_USER_LAST ? id : -1;
}

int FM_FilmDocument_fileName(const struct film_user *film, char out[FILM_FILE_NAME_MAX])
{
    int i, n = 3;
    out[0] = (char)('0' + film->id / 100);
    out[1] = (char)('0' + film->id / 10 % 10);
    out[2] = (char)('0' + film->id % 10);
    for (i = 0; film->name[i] && n < 8; i++) {
        char c = upper(film->name[i]);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
            out[n++] = c;
    }
    strcpy(out + n, ".JSN");
    return n + 4;
}
