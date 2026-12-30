#ifndef FM_XPP_FILM_EDITOR_SURFACE_H
#define FM_XPP_FILM_EDITOR_SURFACE_H

#include "../film_plot.h"

enum FM_FilmEditorPanel {
    FM_FILM_EDITOR_HOME,
    FM_FILM_EDITOR_CURVE,
    FM_FILM_EDITOR_MATRIX,
    FM_FILM_EDITOR_CHROMA,
    FM_FILM_EDITOR_LUMA,
    FM_FILM_EDITOR_ROWS = 4,
};

struct FM_FilmEditorSurface {
    enum FM_FilmEditorPanel panel;
    int selected, dirty, output, saturation, hue;
    int matrix[9], bounds[4], corrections[5], gains[5];
    unsigned int thumbnails;
    const char *name;
    const char *sources[FM_FILM_EDITOR_ROWS];
};

struct FM_FilmEditorSurface FM_FilmEditor_surface(void);
struct film_recipe;
void FM_FilmEditor_plotRecipes(enum FM_FilmEditorPanel kind, struct film_recipe *active,
                               struct film_recipe *saved, int *selection);
void FM_FilmEditor_plot(const struct FM_FilmPlot *plot, enum FM_FilmEditorPanel panel, int thumbnail);
void FM_FilmEditor_surfaceMove(int delta, int adjust);
void FM_FilmEditor_surfaceActivate(void);
void FM_FilmEditor_surfaceBack(void);
void FM_FilmEditor_surfaceLeave(void);
int Focalized_xt20FilmEditorOpen(void);
void Focalized_xt20FilmEditorClose(void);
int Focalized_xt20FilmEditorActive(void);
void Focalized_xt20FilmEditorScreen(void);

#endif
