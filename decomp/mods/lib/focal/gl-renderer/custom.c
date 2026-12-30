#include "custom.h"
#include "x70mod.h"

X70_SHARED struct Focal_LayerGLCustom Focal_LayerGL_customRegistry[FOCAL_LAYER_GL_CUSTOMS];
X70_SHARED unsigned int Focal_LayerGL_customCount;
static X70_SHARED volatile unsigned int custom_enabled[FOCAL_LAYER_GL_CUSTOMS];
static X70_SHARED void (*custom_changed)(void);

int Focal_LayerGL_registerCustom(const struct Focal_LayerGLCustom *custom)
{
    if (!custom || Focal_LayerGL_customCount == FOCAL_LAYER_GL_CUSTOMS) return -1;
    struct Focal_LayerGLCustom *entry = &Focal_LayerGL_customRegistry[Focal_LayerGL_customCount++];
    *entry = *custom;
    return (int)Focal_LayerGL_customCount;
}

static void note_dims(unsigned int index, int enabled)
{
    if (enabled && !Focal_LayerGL_customRegistry[index].dims)
        (void)__sync_fetch_and_or(&Focal_LayerGL_undimmedDrawers, 1u << index);
    else (void)__sync_fetch_and_and(&Focal_LayerGL_undimmedDrawers, ~(1u << index));
}

/* Registered already enabled, without a change notification: no batch drawn
 * before this call can hold the new id, so nothing on screen is stale. A
 * drawer registered while a frame is laid out must not mark that frame stale
 * (the X-E2S first show then waited out its bound for a frame already drawn). */
int Focal_LayerGL_registerEnabledCustom(const struct Focal_LayerGLCustom *custom)
{
    const int id = Focal_LayerGL_registerCustom(custom);
    if (id > 0) {
        (void)__sync_lock_test_and_set(&custom_enabled[id - 1], 1u);
        note_dims((unsigned int)id - 1u, 1);
    }
    return id;
}

void Focal_LayerGL_setCustomChanged(void (*notify)(void))
{
    (void)__sync_lock_test_and_set(&custom_changed, notify);
}

void Focal_LayerGL_customEnable(int id, int enabled)
{
    void (*notify)(void);
    unsigned int desired = enabled != 0;
    if (id < 1 || (unsigned int)id > Focal_LayerGL_customCount) return;
    if (__sync_lock_test_and_set(&custom_enabled[id - 1], desired) == desired) return;
    note_dims((unsigned int)id - 1u, enabled);
    notify = __sync_val_compare_and_swap(&custom_changed, 0, 0);
    if (notify) notify();
}

int Focal_LayerGL_customEnabled(unsigned int index)
{
    return __sync_val_compare_and_swap(&custom_enabled[index], 0, 0);
}

static X70_SHARED void *(*custom_allocate)(unsigned int);
static X70_SHARED void (*custom_release)(void *);

void Focal_LayerGL_setCustomMemory(void *(*allocate)(unsigned int bytes), void (*release)(void *block))
{
    custom_allocate = allocate;
    custom_release = release;
}

void *Focal_LayerGL_customAllocate(unsigned int bytes)
{
    return custom_allocate ? custom_allocate(bytes) : 0;
}

void Focal_LayerGL_customRelease(void *block)
{
    if (custom_release) custom_release(block);
}
