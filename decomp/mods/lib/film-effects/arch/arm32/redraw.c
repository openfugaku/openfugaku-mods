#include "film_effects.h"
#include "x70_menu.h"

void FilmEffects_changed(const void *row)
{
    (void)x70_menu_redraw_after_choice_close(row);
}
