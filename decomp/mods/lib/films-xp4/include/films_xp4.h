#ifndef FILMS_XP4_H
#define FILMS_XP4_H

/* The film setting's slot in ui_setting_code_tables (0x01486530): slot 0x2fc at
 * 0x01487120 holds the film conversion table 0x013188d0. */
#define FILM_XP4_SETTING 0x2fc
/* A row's no-conversion code, and the word that starts the terminator row. */
#define FILM_XP4_NONE 0x7ffffffeu
#define FILM_XP4_END 0xffffu

/* The image-processing film code the body's conversion table gives a UI film code,
 * or FILM_XP4_NONE when the table keeps it. The four-column pair table carries the
 * compatibility handling other bodies pass separately, so there is no second pass. */
unsigned int film_xp4_native_code(unsigned int ui_code);

#endif
