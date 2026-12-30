#ifndef FM_FILM_PLOT_H
#define FM_FILM_PLOT_H

struct film_recipe;

enum FM_FilmPlotRole { FM_FILM_PLOT_INK, FM_FILM_PLOT_ACCENT };

struct FM_FilmPlot {
    int width, height;
    void *context;
    void (*fill)(void *context, int x, int y, int width, int height,
                 enum FM_FilmPlotRole role, unsigned int alpha);
};

void FM_FilmPlot_curve(const struct FM_FilmPlot *c, const struct film_recipe *r,
                       const struct film_recipe *saved, int handle, int thumb);

void FM_FilmPlot_matrix(const struct FM_FilmPlot *c, const struct film_recipe *r, int thumb);
void FM_FilmPlot_chroma(const struct FM_FilmPlot *c, const struct film_recipe *r, int thumb);
void FM_FilmPlot_luma(const struct FM_FilmPlot *c, const struct film_recipe *r, int selected, int thumb);

#endif
