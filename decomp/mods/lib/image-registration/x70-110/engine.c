#include "x70mod.h"
#include "x70_image_registration.h"
#include "owner.h"

/* The names in the symbol table are misleading: these two argument-preserving
 * wrappers program FFF420 through 00931db4/00931fbc, not FFF1C. */
extern void image_conversion_finish_primary(const struct x70_registration_detect_packet *);
extern void image_conversion_finish_secondary(const struct x70_registration_match_packet *);
extern int image_conversion_initialize(void), image_conversion_wait(void);
extern void image_conversion_release(void);
extern void image_conversion_get_parameters(struct x70_registration_stock_command **);
extern int image_conversion_prepare_mode(unsigned int);
extern void image_conversion_begin(unsigned int, unsigned int);

X70_SHARED static struct {
    volatile unsigned int active, completed;
    unsigned int task, core, callback_core, generation, operation, count;
    int prepare_status, release_status;
} engine;

_Static_assert(sizeof(struct x70_registration_stock_command) == 60, "stock command ABI");
_Static_assert(sizeof(struct x70_registration_detect_packet) == 0x9c, "detector packet ABI");
_Static_assert(sizeof(struct x70_registration_match_packet) == 0xec, "matcher packet ABI");

static void completed(void)
{
    engine.callback_core = x70_registration_core();
    __asm__ volatile("dsb sy" ::: "memory");
    engine.completed = 1;
}
static int start(unsigned int generation, unsigned int operation, unsigned int width,
    unsigned int height, unsigned int pitch, unsigned int source, unsigned int destination, unsigned int count,
    const void *packet)
{
    struct x70_registration_stock_command *command;
    unsigned int i;
    if (!x70_registration_task_context()) return X70_REGISTRATION_OWNER;
    if (!__sync_bool_compare_and_swap(&engine.active, 0, 1)) return X70_REGISTRATION_BUSY;
    engine.completed = 0; engine.callback_core = 0;
    engine.generation = generation; engine.operation = operation; engine.count = count;
    engine.task = dispatch_current_task(); engine.core = x70_registration_core();
    engine.prepare_status = engine.release_status = 0;
    image_conversion_initialize();
    image_conversion_get_parameters(&command);
    for (i = 0; i < sizeof(*command)/4; ++i) ((unsigned int *)command)[i] = 0;
    command->operation = operation; command->input_mode = 2;
    command->input = source; command->width = width; command->height = height;
    command->pitch = pitch; command->output_mode = 2;
    command->output = destination; command->output_width = width;
    command->output_height = height; command->output_pitch = pitch;
    command->count = count; command->completed = completed;
    if (operation == 1) image_conversion_finish_primary(packet);
    else image_conversion_finish_secondary(packet);
    engine.prepare_status = image_conversion_prepare_mode(operation);
    if (engine.prepare_status) return X70_REGISTRATION_IO; /* cancel retains/reclaims the acquired engine */
    __asm__ volatile("dsb sy" ::: "memory");
    image_conversion_begin(operation, 2);
    return X70_REGISTRATION_OK;
}
int x70_registration_start_detection(const struct x70_registration_detect_request *r)
{
    struct x70_registration_detect_packet packet;
    int result = x70_registration_prepare_detection(r, &packet);
    if (result) return result;
    return start(r->generation, 1, r->source.width, r->source.height,
        r->source.width*2, r->source.storage.address, r->output.address, r->options.columns * r->options.rows, &packet);
}
int x70_registration_start_matching(const struct x70_registration_match_request *r)
{
    struct x70_registration_match_packet packet;
    int result = x70_registration_prepare_matching(r, &packet);
    if (result) return result;
    return start(r->generation, 2, r->reference[0].width, r->reference[0].height,
        r->reference[0].width*2, r->reference[0].storage.address, r->frame[0].storage.address, r->count, &packet);
}
int x70_registration_start_native_detection(const struct x70_registration_native_detect_request *r)
{
    struct x70_registration_detect_packet packet;
    int result=x70_registration_prepare_native_detection(r,&packet);
    if(result)return result;
    return start(r->generation,1,r->source.row_bytes/2,r->source.rows,r->source.pitch,
        r->source.storage.address,r->output.address,r->options.columns*r->options.rows,&packet);
}
int x70_registration_start_native_matching(const struct x70_registration_native_match_request *r)
{
    struct x70_registration_match_packet packet;
    int result=x70_registration_prepare_native_matching(r,&packet);
    if(result)return result;
    return start(r->generation,2,r->images.reference.row_bytes/2,r->images.reference.rows,r->images.reference.pitch,
        r->images.reference.storage.address,r->images.frame.storage.address,r->count,&packet);
}
static int release(unsigned int generation, int cancel)
{
    if (!x70_registration_task_context() || x70_registration_core() != engine.core || dispatch_current_task() != engine.task)
        return X70_REGISTRATION_OWNER;
    if (!engine.active || generation != engine.generation) return X70_REGISTRATION_INVALID;
    if (!cancel && !engine.completed) return X70_REGISTRATION_PENDING;
    if (!cancel && engine.callback_core != engine.core) return X70_REGISTRATION_IO;
    engine.release_status = image_conversion_wait();
    if (engine.release_status) return X70_REGISTRATION_IO;
    image_conversion_release();
    __asm__ volatile("dsb sy" ::: "memory");
    engine.active = 0;
    return X70_REGISTRATION_OK;
}
int x70_registration_poll(unsigned int generation) { return release(generation, 0); }
int x70_registration_cancel(unsigned int generation) { return release(generation, 1); }
void x70_registration_report(struct x70_registration_report *r)
{
    if (!r) return;
    r->generation = engine.generation; r->operation = engine.operation; r->count = engine.count;
    r->completed = engine.completed; r->active = engine.active;
    r->owner_core = engine.core; r->callback_core = engine.callback_core;
    r->prepare_status = engine.prepare_status; r->release_status = engine.release_status;
}
