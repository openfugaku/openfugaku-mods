#ifndef FM_MATTE_LANES_H
#define FM_MATTE_LANES_H

#include "fm_matte_inset.h"
#include "fm_row_crew.h"

/* FM_Matte_fourTaps' picture, byte for byte, drawn by several processors at once in the picture's own memory. The caller
 * owns the memory, the processors and the caches. The processors' caches must see each other's changes. */

enum { FM_MATTE_LANES = 4, FM_MATTE_LANES_ALIGN = 64 };

struct FM_MatteLanes;

/* The work memory a layout needs; 0 when it cannot be drawn. */
size_t FM_MatteLanes_bytes(const struct FM_crop_layout *layout);

/* The layout, plane and luma of FM_Matte_inset, with its refusals; work is aligned to FM_MATTE_LANES_ALIGN and holds FM_MatteLanes_bytes.
 * `written`, if any, is called by the lane that changed them with each run of bytes, for the lane's cache. `rest`, if any,
 * is called by a lane that has waited for another one for longer than a job takes: it sleeps a little. */
struct FM_MatteLanes *FM_MatteLanes_open(void *pixels, size_t pitch, const struct FM_crop_layout *layout, uint8_t luma,
                                         void *work, size_t work_bytes, void (*written)(void *start, unsigned int bytes),
                                         void (*rest)(void));

/* The jobs left: rows for a crew to share out. 0: every row of the window is written. */
unsigned int FM_MatteLanes_left(const struct FM_MatteLanes *lanes);

/* Up to `jobs` more of them on the crew, whose lanes are numbered below FM_MATTE_LANES. False when the crew did not
 * finish: the picture is then part old and part new, and a late lane may still write to it and to the work memory. */
bool FM_MatteLanes_run(struct FM_MatteLanes *lanes, const struct FM_RowCrew *crew, unsigned int jobs);

/* The caller finishes a picture whose crew did not, once no lane runs any more or ever will: a lane that still did would
 * write into rows that are done. False when a lane ended while it changed the list of jobs: nobody can finish then. */
bool FM_MatteLanes_recover(struct FM_MatteLanes *lanes);
/* After it, up to `jobs` more jobs on the caller, until none is left; the picture is then the one the crew would have made.
 * False, never seen, when the list of jobs gives none out. */
bool FM_MatteLanes_alone(struct FM_MatteLanes *lanes, unsigned int jobs);

#endif
