/* The editor's plots, in the code region that loads after start-up: only the open page draws them. */
#include "film_sims.h"
#include "surface.h"

void FM_FilmEditor_plot(const struct FM_FilmPlot *plot, enum FM_FilmEditorPanel kind, int thumbnail)
{
    struct film_recipe active, saved;
    int selected;
    FM_FilmEditor_plotRecipes(kind, &active, &saved, &selected);
    switch (kind) {
    case FM_FILM_EDITOR_CURVE: {
        FM_FilmPlot_curve(plot, &active, saved.points[0] == 0x7fff ? &active : &saved,
                          thumbnail ? -1 : selected, thumbnail);
        break;
    }
    case FM_FILM_EDITOR_MATRIX: FM_FilmPlot_matrix(plot, &active, thumbnail); break;
    case FM_FILM_EDITOR_CHROMA:
        FM_FilmPlot_chroma(plot, &active, thumbnail);
        break;
    case FM_FILM_EDITOR_LUMA:
        FM_FilmPlot_luma(plot, &active, !thumbnail && selected < 10 ? selected % 5 : -1, thumbnail);
        break;
    default: break;
    }
}
