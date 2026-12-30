#ifndef FOCALIZED_XT20_FILM_EDITOR_PAGE_H
#define FOCALIZED_XT20_FILM_EDITOR_PAGE_H

enum { PLOT_VERTICES = 4 * 80 };

struct Focalized_FilmEditorVertex {
    short x, y;
    unsigned char rgba[4];
};

struct Focalized_FilmEditorPlot {
    struct Focalized_FilmEditorVertex vertices[PLOT_VERTICES];
    unsigned short indices[6 * PLOT_VERTICES / 4];
    unsigned int count;
    int x, y, width, height, dark_ink;
};

extern struct Focalized_FilmEditorPlot Focalized_xt20FilmEditorPlot;
extern unsigned int Focalized_xt20FilmEditorPlotRevision;
extern int Focalized_xt20FilmEditorDrawer;
extern void (*const Focalized_xt20FilmEditorDrawPage)(void);

#endif
