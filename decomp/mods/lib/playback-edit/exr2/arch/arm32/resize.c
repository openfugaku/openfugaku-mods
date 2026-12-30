#include "x70mod.h"
#include <string.h>
#include "../../../include/fm_playback_edit_platform.h"

/* Picture record returned by playback_get_source_dimensions (overlay4b). */
struct playback_source {
    unsigned int unknown_00;
    unsigned short width, height;
    unsigned char unknown_08[8];
    unsigned short prefix, suffix, crop_x, crop_y;
    unsigned char unknown_18[0x1d8 - 0x18];
    unsigned short output_width, output_height, stride;
};

/* The shown picture's record starts with its path, "C:/DCIM/100_FUJI/DSCF0001.JPG" (struct playback_step_record). */
#define PICTURE_RECORD_BYTES 0xbc
void playback_copy_first_buffer(void *record);

/* Request of the JPEG decoder (async_configuration.h): the decoder takes size and tables from the file. */
struct jpeg_decode {
    int mode, format;
    unsigned int width, height, output_width, output_height;
    unsigned int source, bytes, destination, written;
    volatile int status;
    int input_event, output_event, downsample, crop;
    unsigned int right, left, top, bottom;
    void (*completed)(void), (*output_completed)(void);
};
_Static_assert(sizeof(struct jpeg_decode) == 0x54, "stock JPEG decode request");
void channel9_acquire_request(void *request);
void channel9_release(void);
void dispatch_delay_ticks(int ticks);
#define DECODE_TICKS 300 /* of 10 ms: stock's own limit */

/* Playback memory, located per body (PLAYBACK_BUFFERS): the full-size decode
 * plane, the 16 MB file buffer and the screen work memory after it. RESIZE
 * writes its reduced picture and preview into the start of the file buffer
 * (up to +0x64800); the full-size compressed output follows it, inside the buffer. */
#define DECODED_PLANE X70MOD_PLAYBACK_BUFFERS_DECODE
#define DECODED_BYTES (4896u * 3264 * 2)
#define RESIZE_WORK_END (X70MOD_PLAYBACK_BUFFERS_FILE + 0x64800u)
#define COMPRESSED (X70MOD_PLAYBACK_BUFFERS_FILE + 0x75000u)
#define COMPRESSED_BYTES 0xbb8000u
_Static_assert(DECODED_PLANE + DECODED_BYTES <= X70MOD_PLAYBACK_BUFFERS_FILE,
               "decode plane overlaps the file buffer");
_Static_assert(RESIZE_WORK_END <= COMPRESSED &&
               COMPRESSED + COMPRESSED_BYTES <= X70MOD_PLAYBACK_BUFFERS_FILE + X70MOD_PLAYBACK_BUFFERS_FILE_BYTES,
               "compressed output overlaps RESIZE work or screen memory");
/* Stock stops its recording memory manager before playback, and playback
 * keeps to the decode plane, the file buffer and up to 22 MB of screen work:
 * a write watch over 0x04000000..0x20000000 saw PLAY and RESIZE leave
 * 0x09960000..0x13720000 alone (X-E2S, emulator). */
#define WORK_MEMORY (X70MOD_PLAYBACK_BUFFERS_SCREEN_WORK + (32u << 20))
#define WORK_BYTES (144u << 20)
#define QUALITY_FINE 0

void playback_initialize_image_descriptors(void *context, void *source, void *thumbnail_first,
    void *thumbnail_second, void *preview_first, void *auxiliary, void *preview_second,
    unsigned int plane, unsigned int output, unsigned int width, unsigned int height, int padding,
    unsigned int capacity, int quality, int reset, void *metadata, void *result);
int playback_get_source_dimensions(void);
void playback_channel_submit_image(void);
void playback_channel_configure_thumbnail(void);
int playback_dispatch_machine3_events(void);
int playback_machine42_action10_handle_machine3_events(void);
int playback_machine42_action11_handle_machine3_events(void);
int playback_post_event_140f(void);

#define DISPATCH_WAIT 0 /* the RESIZE machine stays in its state */
#define DISPATCH_STOP 12

/* EDITING from the handler's 1 until the edit is finished, then SAVE, LEAVE or DISCARD until stock's next event. */
enum { IDLE, EDITING, SAVE, LEAVE, DISCARD };
static FM_PlaybackEditResize resize_handler;
static volatile unsigned int edit;
static unsigned int save_full_size;

static struct FM_PlaybackEditPicture decoded_picture(const struct playback_source *picture)
{
    struct FM_PlaybackEditPicture decoded = {
        (unsigned char *)(DECODED_PLANE + picture->prefix * 2u), picture->width, picture->height,
        picture->prefix + picture->width + picture->suffix + picture->crop_x + picture->crop_y};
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
    (void)playback_post_event_140f();
}

/* Stock makes the saved picture, its preview and its thumbnail from the decoded plane, one step at a time, starting
 * here. An edit puts this step off until it has ended. */
void FM_PlaybackEditExr2FirstStep(void)
{
    static const struct FM_PlaybackEditMemory memory = {(unsigned char *)WORK_MEMORY, WORK_BYTES};
    const struct FM_PlaybackEditPicture decoded = decoded_picture((void *)playback_get_source_dimensions());

    save_full_size = 0;
    edit = EDITING;
    if (!resize_handler || !resize_handler(&decoded, &memory)) {
        edit = IDLE;
        playback_channel_configure_thumbnail();
    }
}

int FM_PlaybackEditPlatformPhoto(struct FM_PlaybackEditFile *file)
{
    char record[PICTURE_RECORD_BYTES + 1] __attribute__((aligned(4)));
    char *path = record, *name, *c;

    playback_copy_first_buffer(record);
    record[PICTURE_RECORD_BYTES] = 0;
    if (path[0] && path[1] == ':')
        path += 3;
    for (name = c = path; *c; ++c)
        if (*c == '/' || *c == '\\') {
            *c = '\\';
            name = c + 1;
        }
    if (name == path || name - path > (int)sizeof(file->folder) || c - name >= (int)sizeof(file->name))
        return 0;
    name[-1] = 0;
    memcpy(file->folder, path, (unsigned int)(name - path));
    memcpy(file->name, name, (unsigned int)(c - name) + 1u);
    return 1;
}

X70_SHARED static struct jpeg_decode decode;
X70_SHARED static volatile unsigned int decode_ended;

static void decode_completed(void)
{
    decode_ended = 1;
}

int FM_PlaybackEditPlatformDecode(const void *jpeg, unsigned int bytes, const struct FM_PlaybackEditPicture *picture)
{
    int ticks;
    decode = (struct jpeg_decode){.width = picture->width, .height = picture->height, .source = (unsigned int)jpeg,
        .bytes = bytes, .destination = (unsigned int)picture->pixels, .completed = decode_completed};
    decode_ended = 0;
    channel9_acquire_request(&decode);
    for (ticks = 0; !decode_ended && ticks < DECODE_TICKS; ++ticks)
        dispatch_delay_ticks(1);
    channel9_release();
    return decode_ended && decode.status == 0;
}

/* Stock keys and their release (X70_MENU_KEY_RELEASE). */
#define KEY_PLAY 11u
#define KEY_RELEASE 0x80u
int ui_send_event(unsigned int code, unsigned int argument);

static int press(unsigned int key)
{
    return !ui_send_event(key, 0) && !ui_send_event(key | KEY_RELEASE, 0);
}

/* RESIZE's OK (ui_state_0026_event_2_state_0): playback service 0x106 with the operation of the chosen size, a word the
 * engine reports into, the reply token and the two file name prefixes (settings 0x1ce and 0x1cf, four letters each).
 * Size L: the edit replaces the picture anyway. */
#define RESIZE_LARGE 0x3bu
#define RESIZE_REPLY 0x4060000u
#define NAME_PREFIX 0x1ceu
#define NAME_PREFIX_ADOBE 0x1cfu
int playback_service_send_0106(const unsigned int *parameters);
unsigned int ui_allocate_event_token(unsigned int group);
void ui_backup_get_setting_text_forward(unsigned int setting, void *text, unsigned int length, unsigned int unused);
X70_SHARED static unsigned int resize_report;
X70_SHARED static char name_prefixes[10];

/* The engine answers each request with UI event 0x816 and the request's token, or with the token of the UI's last
 * request when one came in while it ran. A request sent before the answer to the one before it cuts that one off, and
 * keys sent before RESIZE's answer abort playback: either leaves playback taking no more keys (X-E2S emulator traces,
 * 12-04). A canceled or failed request is answered with 0x90a. Playback entered by a pressed PLAY ends with the answer
 * to its candidate update (0x11a), a token of group 0x430, after the photo's display. */
#define REQUEST_ANSWERED 0x816u
#define REQUEST_FAILED 0x90au
#define TOKEN_GROUP(token) ((token) >> 16)
#define CANDIDATE_GROUP 0x430u
/* Shared (uncached) and outside the spill region: as cached BSS spilled to the X-E2S's range E, the UI task's 0x430
 * answer never matched and the flow stayed in OPENING (kits 96 and 99); shared, it matched (kit 101, 2026-12-05). */
X70_SHARED static unsigned int resize_token, shown_group;
X70_SHARED static void (*resize_ended)(void), (*photo_shown)(void);

/* The answers seen while PLAY's waits, for USB readback: stock sometimes never gives the one awaited (combined-27). */
X70_SHARED unsigned int FM_PlaybackEdit_seen[16][2], FM_PlaybackEdit_seenCount;

void (*FM_PlaybackEditPlatformAnswered(unsigned int code, unsigned int argument))(void)
{
    void (*answered)(void) = 0;
    if (photo_shown && (code == REQUEST_ANSWERED || code == REQUEST_FAILED)) {
        FM_PlaybackEdit_seen[FM_PlaybackEdit_seenCount % 16u][0] = code;
        FM_PlaybackEdit_seen[FM_PlaybackEdit_seenCount++ % 16u][1] = argument;
    }
    if (code == REQUEST_ANSWERED && photo_shown && TOKEN_GROUP(argument) == shown_group) {
        answered = photo_shown;
        photo_shown = 0;
    } else if ((code == REQUEST_ANSWERED || code == REQUEST_FAILED) && resize_token && argument == resize_token) {
        answered = resize_ended;
        resize_token = 0;
    }
    return answered;
}

int FM_PlaybackEditPlatformPlay(void (*shown)(void))
{
    photo_shown = shown;
    shown_group = CANDIDATE_GROUP;
    if (press(KEY_PLAY))
        return 1;
    photo_shown = 0;
    return 0;
}

unsigned int FM_PlaybackEditPlatformPlayKey(void)
{
    return KEY_PLAY;
}

/* Stock says CANNOT EXECUTE. */
int FM_PlaybackEditPlatformDiscardSays(void)
{
    return 1;
}

void FM_PlaybackEditPlatformForgetShown(void)
{
    photo_shown = 0;
    resize_token = 0;
}

/* After an edit the engine stands on the new photo, still showing the old one. Stock's own handlers for a step of 0
 * (0x103, answered in group 0x402) and then for the display (0x119) show it (X-E2S emulator, 12-04). */
#define STEP_GROUP 0x402u
int ui_state_0022_event_a_state_0_00f8f5cc(void);
int ui_state_0024_event_0_state_0_00f8f8dc(void);

static void display(void)
{
    (void)ui_state_0024_event_0_state_0_00f8f8dc();
}

/* Both are UI state handlers: they return their next state, not an error. */
int FM_PlaybackEditPlatformShowSaved(void)
{
    photo_shown = display;
    shown_group = STEP_GROUP;
    (void)ui_state_0022_event_a_state_0_00f8f5cc();
    return 1;
}

static void send_resize(void)
{
    unsigned int request[5] = {RESIZE_LARGE, (unsigned int)&resize_report, 0, (unsigned int)&name_prefixes[5],
                               (unsigned int)&name_prefixes[0]};
    ui_backup_get_setting_text_forward(NAME_PREFIX, &name_prefixes[0], 4, 0);
    ui_backup_get_setting_text_forward(NAME_PREFIX_ADOBE, &name_prefixes[5], 4, 0);
    request[2] = ui_allocate_event_token(RESIZE_REPLY);
    resize_token = request[2];
    if (playback_service_send_0106(request)) {
        resize_token = 0;
        resize_ended();
    }
}

/* On the photo information page RESIZE fails with a source error (0x91b) and is never answered (kit 128 run B). Stock's
 * PLAYBACK MENU displays the photo again before its RESIZE; so does this, by stock's handler for the plain page
 * (machine 18 event 0, answered in group 0x405), then RESIZE on that answer. The information page also turns on
 * stock's highlight warning (playback service 0x41b). Left on, its next turn-on fails the same way and playback opened
 * on that page never settles (kit 130 run S). So it is turned off first, as stock's own page change does; that is
 * answered in group 0x41b on any page (X-E2S emulator, 12-07). */
#define DISPLAY_GROUP 0x405u
#define HIGHLIGHT_GROUP 0x41bu
int playback_highlight_disable(void);

static void display_then_resize(void)
{
    photo_shown = send_resize;
    shown_group = DISPLAY_GROUP;
    display();
}

int FM_PlaybackEditPlatformResizeShown(void (*ended)(void))
{
    if (resize_token || photo_shown)
        return 0;
    resize_ended = ended;
    photo_shown = display_then_resize;
    shown_group = HIGHLIGHT_GROUP;
    (void)playback_highlight_disable();
    return 1;
}

int FM_PlaybackEditExr2FirstDispatch(void)
{
    return edit == IDLE ? playback_dispatch_machine3_events() : DISPATCH_WAIT;
}

/* The next state, on every event: the put-off step runs on the first one after the edit. A discarded edit skips it and
 * stops the RESIZE machine as stock's own errors do, before anything is compressed or written. */
int FM_PlaybackEditExr2NextDispatch(void)
{
    if (edit == IDLE)
        return playback_dispatch_machine3_events();
    if (edit == EDITING)
        return DISPATCH_WAIT;
    if (edit == DISCARD) {
        edit = IDLE;
        return DISPATCH_STOP;
    }
    save_full_size = edit == SAVE;
    edit = IDLE;
    playback_channel_configure_thumbnail();
    return playback_dispatch_machine3_events() ? DISPATCH_STOP : DISPATCH_WAIT;
}

void FM_PlaybackEditExr2Describe(void *context, void *source, void *thumbnail_first,
    void *thumbnail_second, void *preview_first, void *auxiliary, void *preview_second,
    unsigned int plane, unsigned int output, unsigned int width, unsigned int height, int padding,
    unsigned int capacity, int quality, int reset, void *metadata, void *result)
{
    struct playback_source *picture = (void *)playback_get_source_dimensions();

    if (save_full_size) {
        const struct FM_PlaybackEditPicture decoded = decoded_picture(picture);
        save_full_size = 0;
        picture->output_width = picture->width;
        picture->output_height = picture->height;
        picture->stride = decoded.stride;
        plane = (unsigned int)decoded.pixels;
        output = COMPRESSED;
        width = decoded.width;
        height = decoded.height;
        padding = (int)(decoded.stride - decoded.width);
        capacity = COMPRESSED_BYTES;
        quality = QUALITY_FINE;
    }
    playback_initialize_image_descriptors(context, source, thumbnail_first, thumbnail_second,
        preview_first, auxiliary, preview_second, plane, output, width, height, padding, capacity,
        quality, reset, metadata, result);
}

FM_HOOK_CALL(playback_machine42_action10_handle_machine3_events, playback_channel_configure_thumbnail, 1,
              FM_PlaybackEditExr2FirstStep);
FM_HOOK_CALL(playback_machine42_action10_handle_machine3_events, playback_dispatch_machine3_events, 1,
              FM_PlaybackEditExr2FirstDispatch);
FM_HOOK_CALL(playback_machine42_action11_handle_machine3_events, playback_dispatch_machine3_events, 1,
              FM_PlaybackEditExr2NextDispatch);
FM_HOOK_CALL(playback_channel_submit_image, playback_initialize_image_descriptors, 1,
              FM_PlaybackEditExr2Describe);
