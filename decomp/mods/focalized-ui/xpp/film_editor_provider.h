#ifndef FM_XPP_FOCAL_FILM_EDITOR_PROVIDER_H
#define FM_XPP_FOCAL_FILM_EDITOR_PROVIDER_H

/* The body supplies the Focal surface when its film editor is present. */
int Focalized_xt20FilmEditorActive(void) __attribute__((weak));
void Focalized_xt20FilmEditorClose(void) __attribute__((weak));
void Focalized_xt20FilmEditorScreen(void) __attribute__((weak));
struct Focal_Event;
void FM_XppFocal_BodyFilmEditorEvent(const struct Focal_Event *event)
    __attribute__((weak));

#endif
