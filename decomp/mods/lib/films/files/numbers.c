/* Numbers for new films: which are free, and how many. */
#include "fm_film_files.h"
#include "fm_film_records.h"

/* 1 if a file uses `id`, loaded or not; only meaningful while ready. */
static int taken(unsigned int id)
{
    return FM_filmFiles.taken >> (id - FM_FILM_FIRST) & 1;
}

static int used(unsigned int id)
{
    return FM_FilmRecords_kind(id) != FM_FILM_RECORD_NONE || taken(id);
}

unsigned int FM_FilmFiles_room(void)
{
    unsigned int id, films = 0, numbers = 0, capacity = FM_FilmRecords_capacity();
    if (!FM_FilmFiles_ready()) return 0;
    for (id = FM_FILM_FIRST; id <= FM_FILM_LAST; ++id) {
        films += FM_FilmRecords_kind(id) == FM_FILM_RECORD_FILE;
        numbers += !taken(id);
    }
    /* One more, and a listing would no longer show every file. */
    if (films >= capacity || FM_filmFiles.seen + (FM_FilmLut_bytes() ? 2 : 1) > FM_FILM_FILES_LISTED) return 0;
    return numbers < capacity - films ? numbers : capacity - films;
}

int FM_FilmFiles_newId(void)
{
    unsigned int id;
    if (!FM_FilmFiles_ready())
        return FM_FILM_FILES_UNKNOWN;
    if (!FM_FilmFiles_room())
        return -1;
    for (id = FM_FILM_FIRST; id <= FM_FILM_LAST; id++)
        if (!used(id))
            return (int)id;
    /* Built-ins keep every number for the owner's films: once the others are
     * used, a new film takes a built-in's number, and its file replaces that
     * built-in until it is removed from the SD card. */
    for (id = FM_FILM_FIRST; id <= FM_FILM_LAST; id++)
        if (FM_FilmRecords_kind(id) == FM_FILM_RECORD_BUILT_IN && !taken(id))
            return (int)id;
    return -1;
}

int FM_FilmFiles_saveId(unsigned int id, bool as_new, bool has_file)
{
    if (!FM_FilmFiles_ready())
        return FM_FILM_FILES_UNKNOWN;
    if (!as_new && id >= FM_FILM_FIRST && id <= FM_FILM_LAST && (has_file || !used(id)))
        return (int)id;
    return FM_FilmFiles_newId();
}
