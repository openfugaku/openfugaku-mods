#include "playback_source.h"
#include "playback/engine/media/playback_region_render_state.h"

/* The stream request carries the parsed source belonging to this decode,
 * independently of the browser's currently selected photo. */
const struct playback_source_image *shape_playback_stream_source(void)
{
    return (const void *)playback_stream_processing_state.request->unknown_04[0];
}
