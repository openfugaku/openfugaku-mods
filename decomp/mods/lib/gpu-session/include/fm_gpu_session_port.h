#ifndef FM_GPU_SESSION_PORT_H
#define FM_GPU_SESSION_PORT_H

/* What the session (session.c) asks of a body's provider, and what the
 * provider calls back. For providers and the host check (which answers it
 * with a counting fake); a client includes fm_gpu_session.h only. */

#include <stdint.h>
#include "fm_gpu_session.h"

/* 1 when the body's EGL and GL routines are found and bound (fm_gles.h). */
int FM_GpuSessionPort_available(void);
/* Stock's EGL display. */
void *FM_GpuSessionPort_display(void);
/* EGL, as the standard names them. */
uint32_t FM_GpuSessionPort_eglError(void);
uint32_t FM_GpuSessionPort_queryApi(void);
uint32_t FM_GpuSessionPort_bindApi(uint32_t api);
void *FM_GpuSessionPort_currentContext(void);
void *FM_GpuSessionPort_currentSurface(int32_t which);
void *FM_GpuSessionPort_currentDisplay(void);
uint32_t FM_GpuSessionPort_chooseConfig(void *display, const int32_t *attributes, void **config,
                                        int32_t size, int32_t *count);
uint32_t FM_GpuSessionPort_querySurface(void *display, void *surface, int32_t attribute,
                                        int32_t *value);
void *FM_GpuSessionPort_createContext(void *display, void *config, void *share,
                                      const int32_t *attributes);
uint32_t FM_GpuSessionPort_destroyContext(void *display, void *context);
void *FM_GpuSessionPort_createPbuffer(void *display, void *config, const int32_t *attributes);
void *FM_GpuSessionPort_createPbufferFromClientBuffer(void *display, uint32_t type, void *buffer,
                                                      void *config, const int32_t *attributes);
uint32_t FM_GpuSessionPort_destroySurface(void *display, void *surface);
uint32_t FM_GpuSessionPort_makeCurrent(void *display, void *draw, void *read, void *context);
/* GL of the current context. */
uint32_t FM_GpuSessionPort_glError(void);
void FM_GpuSessionPort_glFinish(void);
/* The attributes of the session's context, ended by EGL_NONE. */
const int32_t *FM_GpuSessionPort_contextAttributes(void);
/* The OpenVG image handle of a stock picture. */
void *FM_GpuSessionPort_pictureImage(void *picture);
/* Stock's display lock, which stock's composing holds around the two
 * places below. */
void FM_GpuSessionPort_lock(void);
void FM_GpuSessionPort_unlock(void);
/* Run function(context) on the running task with its stack moved to
 * stack. 0 when refused; then nothing ran. */
int FM_GpuSessionPort_onStack(void *stack, uint32_t bytes, void (*function)(void *), void *context);
/* A counter, its claimed frequency (0: not told), the kernel's
 * milliseconds, and stock's page-table count (0: none). */
uint64_t FM_GpuSessionPort_ticks(void);
uint32_t FM_GpuSessionPort_tickHz(void);
uint32_t FM_GpuSessionPort_milliseconds(void);
uint32_t FM_GpuSessionPort_pages(void);
/* The address of the color memory a new surface without storage of its own
 * takes when it is first made current (route OUTPUT's target), now; 0 when
 * the body does not tell. */
uintptr_t FM_GpuSessionPort_aliasMemory(void);
/* The driver's memory now (struct FM_GpuDriverMemory): 1, or 0 when the
 * body does not tell (then nothing is refused for memory). Any task. */
int FM_GpuSessionPort_memory(struct FM_GpuDriverMemory *out);
/* 1 from the first sign that stock is switching the camera off, and for
 * good: stock's own record that its power switch went to off, or stock's
 * display ended. 0 on a body that tells neither. A read, from any task.
 * Stock's power-off sequence waits for its display update and later ends
 * the display with the display lock held: a session must be gone, and
 * nothing may ask for a composition, well before that. */
int FM_GpuSessionPort_stockOff(void);

/* The provider calls these on stock's composing task, under stock's display
 * lock, once per output of a composition: before stock paints the output
 * (stock's context is current on `surface`), and after stock's painting of
 * it is finished and before stock copies it to the panel's memory. */
void FM_GpuSession_painting(void *surface, uint32_t width, uint32_t height);
/* `memory`: the address of the output's color memory, 0 when the body does
 * not tell. */
void FM_GpuSession_painted(void *surface, uint32_t width, uint32_t height, uintptr_t memory);
/* The provider calls this on stock's composing task when stock is about to
 * destroy its EGL display, its context and its surfaces (the camera is
 * switched off), before the first of those calls. Stock's display lock is
 * held by the task that asked stock to end, so nothing here takes it. What
 * the session made is destroyed first and the session is unavailable. */
void FM_GpuSession_stockEnding(void);

#endif
