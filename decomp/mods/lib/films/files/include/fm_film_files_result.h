#ifndef FM_FILM_FILES_RESULT_H
#define FM_FILM_FILES_RESULT_H

/* How a save, a removal or an adoption of a film's files goes (fm_film_files.h), alone for code that also builds
 * without lib/films/files. */
enum FM_FilmFilesResult {
    FM_FILM_FILES_IDLE,                 /* nothing was asked for yet */
    FM_FILM_FILES_WORKING,
    FM_FILM_FILES_DONE,                 /* saved, read back and equal; or removed */
    FM_FILM_FILES_BUSY,                 /* not started, or the storage queue stayed another's: nothing written */
    FM_FILM_FILES_FAILED,
};

#endif
