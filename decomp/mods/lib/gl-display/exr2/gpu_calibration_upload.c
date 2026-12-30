#ifdef FM_GPU_CALIBRATION
#include "api.h"
#include "fm_gpu_calibration.h"
#include "fm_caches.h"
#include "gen/gl_display_target.generated.h"
#include <string.h>
#include "graphics/openvg/core/vgc_commands.h"

/* graphics/gles/gles_buffer_uploads.c binds GL_ARRAY_BUFFER at slot
 * zero, word two of the window at commands + 0x1420 on EXR II. */
struct calibration_buffer {
    unsigned char *bytes;
    unsigned int physical_address;
    int byte_count;
};

/* Only the calibration owns this buffer. The previous export completed
 * and reached the output callback before another sample can start.
 * Match the cached upload in the measured sweep without a GL finish. */
int FM_GPU_writeGeometry(const void *source, unsigned int bytes)
{
    struct gles_context *context = gles_device_get_backend_object();
    const struct calibration_buffer *buffer;
    if (!context || !context->commands) return -1;
    buffer = *(struct calibration_buffer *const *)((unsigned char *)context->commands +
                                                   0x1420u + 2u * 4u);
    if (!buffer || !buffer->bytes || buffer->byte_count <= 0 ||
        bytes > (unsigned int)buffer->byte_count || (bytes & 3u)) return -1;
    void *address = (void *)((unsigned int)buffer->bytes & ~GL_DISPLAY_UNCACHED_ALIAS);
    memcpy(address, source, bytes);
    /* The stock GL array buffer. */
    return FM_Caches_transferEnclosing(address, bytes, FM_CACHES_CLEAN, FM_CACHES_NONE) ? 0 : -1;
}
#endif
