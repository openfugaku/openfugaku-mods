/* X-Processor Pro RESIZE (xt20-211), the counterpart of ../../../exr2: the same playback machine with the same states. Its
 * first action decodes the photo and starts the first reduction, its second makes one picture after the other, and
 * the last description names what the encoder compresses. The calls those three make are the hooks below. */
#include "x70mod.h"
#include <string.h>
#include "fm_caches.h"
#include "fm_camera_state.h"
#include "x70_menu.h"
#include "../../../include/fm_playback_edit_platform.h"

/* The record of the picture RESIZE works on. */
struct playback_source {
    unsigned char unknown_00[2];
    unsigned short width, height;
    unsigned char unknown_06[8];
    unsigned short prefix, suffix, crop_x, crop_y;
    unsigned char unknown_16[0x48c - 0x16];
    unsigned short output_width, output_height, stride;
};
_Static_assert(__builtin_offsetof(struct playback_source, prefix) == 0x0e, "source record");
_Static_assert(__builtin_offsetof(struct playback_source, output_width) == 0x48c, "source record's output size");

/* The shown photo's record: its path is "A:\DCIM\100_FUJI\DSCF0001.JPG". */
#define PHOTO_PATH 0x14u
#define PHOTO_PATH_BYTES 44u
extern unsigned char play_frame_record[];

/* Request of the JPEG decoder. It takes the tables from the file; the size is what the file must have. */
struct jpeg_decode {
    unsigned char mode, format, reserved_02[2];
    unsigned int width, height, output_width, output_height;
    unsigned int source, bytes, destination, written;
    volatile unsigned char status;
    unsigned char reserved_25[3];
    unsigned int input_event, output_event;
    unsigned char downsample, crop, reserved_32[2];
    unsigned int right, left, top, bottom;
    void (*stopped)(void), (*completed)(void); /* in the decoder's interrupt */
};
_Static_assert(__builtin_offsetof(struct jpeg_decode, status) == 0x24, "decode status");
_Static_assert(sizeof(struct jpeg_decode) == 0x4c, "decode request");
extern int jpeg_decode_start(void *request);
extern int jpeg_decode_stop(void);
extern int dispatch_delay_request(int milliseconds);
#define DECODE_STEP_MS 10
#define DECODE_MS 3000 /* stock's own limit */

#define DECODED_PLANE XPP_PLAY_DECODE_AREA_1
_Static_assert(DECODED_PLANE + XPP_PLAY_DECODE_AREA_BYTES <= XPP_PLAYBACK_EDIT_FILE_START, "decode plane overlaps the file buffer");
_Static_assert(XPP_PLAYBACK_EDIT_COMPRESSED >= XPP_PLAYBACK_EDIT_REDUCED_END &&
               XPP_PLAYBACK_EDIT_COMPRESSED + XPP_PLAYBACK_EDIT_COMPRESSED_BYTES <= XPP_PLAYBACK_EDIT_FILE_END,
               "compressed output overlaps RESIZE's reduced pictures or the memory after the file buffer");
_Static_assert(XPP_PLAYBACK_EDIT_CAPACITY <= XPP_PLAYBACK_EDIT_COMPRESSED_BYTES, "the output buffer is smaller than the encoder may fill");
#define QUALITY_FINE 0

/* Opening PLAY, stock maps this memory uncached. An edit reads and writes hundreds of megabytes there, so for its time the
 * memory lent to it and the whole megabytes of the decoded plane are cached. Both processors' caches agree, and stock maps
 * the uncached alias of memory read-only, so the edit has the memory's own addresses. */
extern int memory_attributes_set(unsigned int start, unsigned int bytes, unsigned int flags);
#define CACHED 3u
#define UNCACHED 11u
#define MEGABYTE (1u << 20)
#define PLANE_START ((DECODED_PLANE + MEGABYTE - 1u) & ~(MEGABYTE - 1u))
#define PLANE_END ((DECODED_PLANE + XPP_PLAY_DECODE_AREA_BYTES) & ~(MEGABYTE - 1u))
_Static_assert(XPP_PLAYBACK_EDIT_WORK % MEGABYTE == 0 && XPP_PLAYBACK_EDIT_WORK_BYTES % MEGABYTE == 0, "whole sections");

static void map(unsigned int flags)
{
    (void)memory_attributes_set(PLANE_START, PLANE_END - PLANE_START, flags);
    (void)memory_attributes_set(XPP_PLAYBACK_EDIT_WORK, XPP_PLAYBACK_EDIT_WORK_BYTES, flags);
}

__attribute__((long_call)) extern void playback_describe_image(void *context, void *source, void *thumbnail_first,
    void *thumbnail_second, void *preview_first, void *auxiliary, void *preview_second,
    unsigned int plane, unsigned int output, unsigned int width, unsigned int height, int padding,
    unsigned int capacity, int quality, int reset, void *metadata, void *result);
__attribute__((long_call)) extern struct playback_source *playback_resize_source(void);
__attribute__((long_call)) extern void playback_resize_first_step(void);
__attribute__((long_call)) extern int playback_resize_dispatch(void);
__attribute__((long_call)) extern int playback_resize_step_done(void);
extern char playback_resize_first_step_call[], playback_resize_first_dispatch_call[], playback_resize_next_dispatch_call[],
    playback_resize_describe_call[];

#define DISPATCH_WAIT 0 /* the RESIZE machine stays in its state */
#define DISPATCH_STOP 12

/* EDITING from the handler's 1 until the edit is finished, then SAVE, LEAVE or DISCARD until stock's next event. */
enum { IDLE, EDITING, SAVE, LEAVE, DISCARD };
static FM_PlaybackEditResize resize_handler;
static volatile unsigned int edit;
static unsigned int save_full_size;

/* Stock has a second plan with another decoded plane, which the memory above does not fit. */
extern const volatile unsigned int play_buffer_plan[];
static int decoded_there(void)
{
    return play_buffer_plan[7] == DECODED_PLANE;
}

static struct FM_PlaybackEditPicture decoded_picture(const struct playback_source *picture)
{
    struct FM_PlaybackEditPicture decoded = {
        (unsigned char *)(DECODED_PLANE + picture->prefix * 2u), picture->width, picture->height,
        (unsigned int)(picture->prefix + picture->width + picture->suffix + picture->crop_x + picture->crop_y)};
    return decoded;
}

FM_PlaybackEditResize FM_PlaybackEditPlatformOnResize(FM_PlaybackEditResize handler)
{
    FM_PlaybackEditResize previous = resize_handler;
    resize_handler = handler;
    return previous;
}

void FM_PlaybackEditPlatformFinish(enum FM_PlaybackEditEnd end)
{
    edit = end == FM_PLAYBACK_EDIT_SAVE ? SAVE : end == FM_PLAYBACK_EDIT_DISCARD ? DISCARD : LEAVE;
    (void)playback_resize_step_done();
}

/* Stock makes the saved picture, its preview and its thumbnail from the decoded plane, one step at a time, starting
 * here. An edit puts this step off until it has ended. */
static void first_step(void)
{
    static const struct FM_PlaybackEditMemory memory = {
        (unsigned char *)XPP_PLAYBACK_EDIT_WORK, XPP_PLAYBACK_EDIT_WORK_BYTES};
    const struct FM_PlaybackEditPicture decoded = decoded_picture(playback_resize_source());

    save_full_size = 0;
    if (resize_handler && decoded_there()) {
        edit = EDITING;
        map(CACHED);
        if (resize_handler(&decoded, &memory))
            return;
        map(UNCACHED);
        edit = IDLE;
    }
    playback_resize_first_step();
}

int FM_PlaybackEditPlatformPhoto(struct FM_PlaybackEditFile *file)
{
    char record[PHOTO_PATH_BYTES + 1u], *path = record, *name, *c;

    memcpy(record, play_frame_record + PHOTO_PATH, PHOTO_PATH_BYTES);
    record[PHOTO_PATH_BYTES] = 0;
    if (path[0] && path[1] == ':')
        path += 3;
    for (name = c = path; *c; ++c)
        if (*c == '\\')
            name = c + 1;
    if (name == path || name - path > (int)sizeof(file->folder) || c - name >= (int)sizeof(file->name))
        return 0;
    name[-1] = 0;
    memcpy(file->folder, path, (unsigned int)(name - path));
    memcpy(file->name, name, (unsigned int)(c - name) + 1u);
    return 1;
}

X70_SHARED static struct jpeg_decode decode;
X70_SHARED static volatile unsigned int decode_ended;

/* The decoder's interrupt: it calls `stopped` at the end of every decode, with status 0 when all of it was read, and
 * `completed` only in its partial mode. jpeg_decode_stop calls neither. */
static void decode_stopped(void)
{
    decode_ended = 1;
}

int FM_PlaybackEditPlatformDecode(const void *jpeg, unsigned int bytes, const struct FM_PlaybackEditPicture *picture)
{
    const unsigned int plane = picture->stride * picture->height * 2u;
    int waited;
    /* the decoder reads and writes memory: the file must be there, and no line of the picture may be written over it */
    if (!FM_Caches_transfer(jpeg, (bytes + 31u) & ~31u, FM_CACHES_CLEAN, FM_CACHES_NONE) ||
        !FM_Caches_claim(picture->pixels, plane, FM_CACHES_NONE))
        return 0;
    decode = (struct jpeg_decode){.width = picture->width, .height = picture->height,
        .source = (unsigned int)jpeg, .bytes = bytes, .destination = (unsigned int)picture->pixels,
        .stopped = decode_stopped, .completed = decode_stopped};
    decode_ended = 0;
    if (jpeg_decode_start(&decode)) {
        (void)jpeg_decode_stop();
        return 0;
    }
    for (waited = 0; !decode_ended && waited < DECODE_MS; waited += DECODE_STEP_MS)
        (void)dispatch_delay_request(DECODE_STEP_MS);
    (void)jpeg_decode_stop();
    (void)FM_Caches_transfer(picture->pixels, plane, FM_CACHES_INVALIDATE, FM_CACHES_NONE); /* lines read early */
    return decode_ended && decode.status == 0;
}

/* PLAY and its release, as stock's key task posts them. */
#define KEY_PLAY 10u
#define KEY_RELEASE 0x800u
struct ui_message { unsigned int code, argument, rest[12]; };
extern int ui_post_message(const struct ui_message *message);

unsigned int FM_PlaybackEditPlatformPlayKey(void)
{
    return KEY_PLAY;
}

static int post(unsigned int code)
{
    const struct ui_message message = {.code = code};
    return ui_post_message(&message);
}

/* RESIZE's two requests, as its size list (enter) and its OK send them: the operation, the shown photo's record, the reply
 * token and the two file name prefixes ("_DSF" and "DSCF"). Size M: the edit replaces the picture anyway. */
struct resize_request {
    unsigned short operation, reserved;
    void *photo;
    unsigned int token;
    const char *prefix, *prefix_adobe;
};
#define RESIZE_ENTER 78u
#define RESIZE_MEDIUM 63u
#define RESIZE_REPLY 0x4060000u
#define NAME_STEP 5u
extern int playback_resize_send(const struct resize_request *request);
extern unsigned int ui_allocate_event_token(unsigned int group);
extern const char playback_name_prefixes[];

/* The engine answers each request with UI event 0x801b and the request's token, and one that failed, or that a discarded
 * edit stopped, with 0x900a. A request sent before the answer to the one before it cuts that one off. PLAY from shooting
 * sends three: to open (group 0x400), for a step of 0 (0x402) and for the display (0x405), which is answered once the
 * photo is shown. */
#define REQUEST_ANSWERED 0x801bu
#define REQUEST_FAILED 0x900au
#define TOKEN_GROUP(token) ((token) >> 16)
#define STEP_GROUP 0x402u
#define DISPLAY_GROUP 0x405u
X70_SHARED static unsigned int resize_token, shown_group;
X70_SHARED static void (*resize_answered)(void), (*resize_ended)(void), (*photo_shown)(void);

void (*FM_PlaybackEditPlatformAnswered(unsigned int code, unsigned int argument))(void)
{
    void (*answered)(void) = 0;
    if (code == REQUEST_ANSWERED && photo_shown && TOKEN_GROUP(argument) == shown_group) {
        answered = photo_shown;
        photo_shown = 0;
    } else if ((code == REQUEST_ANSWERED || code == REQUEST_FAILED) && resize_token && argument == resize_token) {
        answered = code == REQUEST_FAILED ? resize_ended : resize_answered;
        resize_token = 0;
    }
    return answered;
}

int FM_PlaybackEditPlatformPlay(void (*shown)(void))
{
    photo_shown = shown;
    shown_group = DISPLAY_GROUP;
    if (!post(KEY_PLAY) && !post(KEY_PLAY | KEY_RELEASE))
        return 1;
    photo_shown = 0;
    return 0;
}

void FM_PlaybackEditPlatformForgetShown(void)
{
    photo_shown = 0;
    resize_token = 0;
}

/* Stock shows no message for a RESIZE that a discarded edit stopped. */
int FM_PlaybackEditPlatformDiscardSays(void)
{
    return 0;
}

/* After an edit stock's own handler steps on by one photo, modulo a count that does not include the new file yet: behind the
 * last photo that is the first one. The new file is selected by its path instead, as stock selects a search result, and
 * then displayed by stock's handler, which returns its next state, not an error. */
extern int ui_playback_step_photo(void);
extern int ui_playback_display_photo(void);
extern void play_select_path(void (*done)(int status), void *descriptor, unsigned int mode, const char *path);
extern char play_frame_descriptor[], play_saved_path[];
extern void play_sync_index(void);
extern int play_copy_descriptor(void);
extern void play_apply_frame(unsigned int);

static void display(void)
{
    (void)ui_playback_display_photo();
}

static void step(void)
{
    photo_shown = display;
    shown_group = STEP_GROUP;
    (void)ui_playback_step_photo();
}

static void selected(void)
{
    if (FM_CameraState_mode() != FM_CAMERA_STATE_PLAYBACK) return;
    play_sync_index();
    (void)play_copy_descriptor();
    play_apply_frame(0);
    display();
}

/* Stock's file task. */
static void select_done(int status)
{
    (void)x70_menu_post(status ? step : selected);
}

int FM_PlaybackEditPlatformShowSaved(void)
{
    if (play_saved_path[1] == ':')
        play_select_path(select_done, play_frame_descriptor, 1, play_saved_path);
    else
        step();
    return 1;
}

static void send(unsigned int operation, void (*answered)(void))
{
    const struct resize_request request = {
        .operation = (unsigned short)operation, .photo = play_frame_record, .token = ui_allocate_event_token(RESIZE_REPLY),
        .prefix = playback_name_prefixes + NAME_STEP, .prefix_adobe = playback_name_prefixes};
    resize_answered = answered;
    resize_token = request.token;
    if (playback_resize_send(&request)) {
        resize_token = 0;
        resize_ended();
    }
}

static void resize_entered(void)
{
    send(RESIZE_MEDIUM, resize_ended);
}

static void enter_resize(void)
{
    send(RESIZE_ENTER, resize_entered);
}

/* Stock's PLAYBACK MENU displays the photo again on the plain page before its RESIZE; so does this. */
int FM_PlaybackEditPlatformResizeShown(void (*ended)(void))
{
    if (resize_token || photo_shown || !decoded_there())
        return 0;
    resize_ended = ended;
    photo_shown = enter_resize;
    shown_group = DISPLAY_GROUP;
    display();
    return 1;
}

static int first_dispatch(void)
{
    return edit == IDLE ? playback_resize_dispatch() : DISPATCH_WAIT;
}

/* The next state, on every event: the put-off step runs on the first one after the edit. A discarded edit skips it and
 * stops the RESIZE machine as stock's own errors do, before anything is compressed or written. */
static int next_dispatch(void)
{
    unsigned int end = edit;
    if (end == IDLE)
        return playback_resize_dispatch();
    if (end == EDITING)
        return DISPATCH_WAIT;
    map(UNCACHED);
    edit = IDLE;
    if (end == DISCARD)
        return DISPATCH_STOP;
    save_full_size = end == SAVE;
    playback_resize_first_step();
    return playback_resize_dispatch() ? DISPATCH_STOP : DISPATCH_WAIT;
}

static void describe(void *context, void *source, void *thumbnail_first, void *thumbnail_second, void *preview_first,
    void *auxiliary, void *preview_second, unsigned int plane, unsigned int output, unsigned int width, unsigned int height,
    int padding, unsigned int capacity, int quality, int reset, void *metadata, void *result)
{
    if (save_full_size) {
        struct playback_source *picture = playback_resize_source();
        const struct FM_PlaybackEditPicture decoded = decoded_picture(picture);
        save_full_size = 0;
        picture->output_width = picture->width;
        picture->output_height = picture->height;
        picture->stride = (unsigned short)decoded.stride;
        plane = (unsigned int)decoded.pixels;
        output = XPP_PLAYBACK_EDIT_COMPRESSED;
        width = decoded.width;
        height = decoded.height;
        padding = (int)(decoded.stride - decoded.width);
        capacity = XPP_PLAYBACK_EDIT_CAPACITY; /* not the buffer: a larger file is cut off in playback */
        quality = QUALITY_FINE;
    }
    playback_describe_image(context, source, thumbnail_first, thumbnail_second, preview_first, auxiliary, preview_second,
        plane, output, width, height, padding, capacity, quality, reset, metadata, result);
}

FM_HOOK_BL((unsigned int)playback_resize_first_step_call, first_step);
FM_HOOK_BL((unsigned int)playback_resize_first_dispatch_call, first_dispatch);
FM_HOOK_BL((unsigned int)playback_resize_next_dispatch_call, next_dispatch);
FM_HOOK_BL((unsigned int)playback_resize_describe_call, describe);
