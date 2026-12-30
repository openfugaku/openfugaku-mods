/* Resident film editor lifecycle and GL rendering on the X-T20. */
#include "api.h"
#include "fm_event.h"
#include "focal_layer_gl.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "x70_gles.h"
#include "../film-editor/xpp/surface.h"

#pragma weak FM_FilmEditor_surface
#pragma weak FM_FilmEditor_surfaceLeave
#pragma weak FM_FilmEditor_surfaceMove
#pragma weak FM_FilmEditor_surfaceActivate
#pragma weak FM_FilmEditor_surfaceBack

#include "xt20_film_editor_page.h"

struct Focalized_FilmEditorPlot Focalized_xt20FilmEditorPlot;
unsigned int Focalized_xt20FilmEditorPlotRevision;
int Focalized_xt20FilmEditorDrawer;
static int opened;

static int draw_plot(void *context, const struct Focal_LayerGLCustomFrame *frame)
{
    const struct Focalized_FilmEditorPlot *g = context;
    const struct Focal_LayerGLCustomValues values = Focal_LayerGL_readValues(frame);
    if (!g->count || values.value != Focalized_xt20FilmEditorPlotRevision) return 0;
    gles_disable(GL_TEXTURE_2D);
    gles_disable_client_state(GL_TEXTURE_COORD_ARRAY);
    gles_enable_client_state(GL_COLOR_ARRAY);
    gles_enable(GL_BLEND);
    gles_bind_buffer(GL_ARRAY_BUFFER, 0);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    gles_vertex_pointer(2, GL_SHORT, sizeof(g->vertices[0]), &g->vertices[0].x);
    gles_color_pointer(4, GL_UNSIGNED_BYTE, sizeof(g->vertices[0]), &g->vertices[0].rgba);
    gles_draw_elements(GL_TRIANGLES, (int)(g->count * 6 / 4), GL_UNSIGNED_SHORT, g->indices);
    return 0;
}

static void register_drawer(void)
{
    if (!FM_FilmEditor_surface || Focalized_xt20FilmEditorDrawer) return;
    Focalized_xt20FilmEditorDrawer = Focal_LayerGL_registerCustom(&(struct Focal_LayerGLCustom){
        .draw = draw_plot, .context = &Focalized_xt20FilmEditorPlot,
    });
    if (Focalized_xt20FilmEditorDrawer < 1) return;
    for (unsigned int i = 0; i < PLOT_VERTICES; i += 4) {
        unsigned short *p = Focalized_xt20FilmEditorPlot.indices + i * 6 / 4;
        p[0] = i; p[1] = i + 1; p[2] = i + 2;
        p[3] = i; p[4] = i + 2; p[5] = i + 3;
    }
    Focal_LayerGL_customEnable(Focalized_xt20FilmEditorDrawer, 1);
}
FM_ON(FM_BootScreenOn, register_drawer);

int Focalized_xt20FilmEditorOpen(void)
{
    if (Focalized_xt20FilmEditorDrawer < 1) return 0;
    opened = 1;
    FM_FocalHost_redraw();
    return 1;
}

int Focalized_xt20FilmEditorActive(void) { return opened; }

void Focalized_xt20FilmEditorClose(void)
{
    if (!opened) return;
    opened = 0;
    if (FM_FilmEditor_surfaceLeave) FM_FilmEditor_surfaceLeave();
    FM_FocalHost_redraw();
}

void Focalized_xt20FilmEditorScreen(void)
{
    if (opened) Focalized_xt20FilmEditorDrawPage();
}

/* The body translates shared Focal events to the film editor's surface ABI. */
void FM_XppFocal_BodyFilmEditorEvent(const struct Focal_Event *event)
{
    if (event->kind == FOCAL_BACK && FM_FilmEditor_surfaceBack) FM_FilmEditor_surfaceBack();
    if (event->kind == FOCAL_ACTIVATE && FM_FilmEditor_surfaceActivate) FM_FilmEditor_surfaceActivate();
    if (event->kind == FOCAL_MOVE && FM_FilmEditor_surfaceMove) {
        const int adjust = event->direction == FOCAL_LEFT || event->direction == FOCAL_RIGHT;
        const int delta = event->direction == FOCAL_LEFT || event->direction == FOCAL_UP ? -1 : 1;
        FM_FilmEditor_surfaceMove(delta, adjust);
    }
    if (event->kind == FOCAL_ADJUST && FM_FilmEditor_surfaceMove) FM_FilmEditor_surfaceMove(event->amount, 1);
}
