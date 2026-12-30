#ifndef FOCALIZED_FILM_EDITOR_PRESENTATION_H
#define FOCALIZED_FILM_EDITOR_PRESENTATION_H

#include <stdint.h>

#include "fm_menu.h"

struct Focalized_FilmEditorPresentation {
    FM_MenuViewFunction *view;
    struct FM_MenuView menu_view;
    uint32_t underneath;
    uint8_t presented;
    void (*dismiss)(void *context);
    void (*dismissed)(void *context);
    void *context;
};

/* Present the Film Editor over its retained recipe page. The page's Focal
 * state stays mounted while the editor enters and leaves. The film-editor
 * mod defines it; 0 when that mod is absent. */
void Focalized_FilmEditorPresentation(
    const struct Focalized_FilmEditorPresentation *props) __attribute__((weak));

#endif
