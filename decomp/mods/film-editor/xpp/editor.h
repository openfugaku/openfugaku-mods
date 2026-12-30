#ifndef FM_XPP_FILM_EDITOR_H
#define FM_XPP_FILM_EDITOR_H

struct film_recipe;
struct film_user;
extern const struct film_recipe FM_FilmEditor_provia;
int FM_FilmEditor_previewAllowed(void);
void FM_FilmEditor_preview(const struct film_recipe *recipe);
int FM_FilmEditor_format(const struct film_user *film, const struct film_recipe *original,
                         const char *source, char *out, int capacity);

#endif
