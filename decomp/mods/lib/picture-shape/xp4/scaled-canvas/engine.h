#ifndef FM_SCALED_CANVAS_ENGINE_H
#define FM_SCALED_CANVAS_ENGINE_H

#include "fm_matte_inset.h"

/* A photo's border drawn by the camera's resize engine (lib/matte/inset's bands), with the four cores behind it. */

/* The plan of the bands and a slot of the image pool for them. False with nothing kept: the lanes have the photo. */
bool FM_PictureShape_engineOpen(const struct FM_crop_layout *layout);

enum engine_step {
    ENGINE_MORE, ENGINE_DONE,
    ENGINE_LANES,         /* the engine could not be had: nothing is drawn, and the lanes are open for the photo */
    ENGINE_FAILED,        /* the photo is part old and part new */
};
/* The next band. The whole picture has to be there from the first call on. */
enum engine_step FM_PictureShape_engineDraw(void *pixels, size_t pitch, const struct FM_crop_layout *layout, uint8_t luma);

/* Gives the slot back; nothing when none is open. */
void FM_PictureShape_engineClose(void);

/* A border around the photo at its own size (canvas.h): the engine copies the picture into the canvas a band of rows at a
 * time, the cores draw the border and copy what the engine does not. The picture is only read. */
bool FM_PictureShape_engineUsable(void);        /* false once a pass has gone wrong */
void FM_PictureShape_aroundOpen(void);
enum around_step {
    AROUND_MORE, AROUND_DONE,
    AROUND_REFUSED,             /* an address or a size does not fit: nothing is drawn */
};
enum around_step FM_PictureShape_aroundDraw(const void *pixels, size_t pitch, const struct FM_crop_layout *layout, uint8_t luma,
                                            void *canvas, size_t canvas_pitch, size_t canvas_bytes);
bool FM_PictureShape_aroundStuck(void);          /* the engine could not be stopped and may still write into the canvas */

#endif
