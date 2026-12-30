/* Stock's print task ("wificont", overlay4b) runs one step for each event:
 * scale, turn, check the printer and apply its level tables, encode a JPEG,
 * send, poll. Each hook replaces one call of a step for a square print and
 * makes the same call otherwise, so stock keeps the order, cancellation,
 * errors and polling. */
#include "x70mod.h"
#include "../../../include/fm_instax_print_platform.h"

/* Stock's print state from the photo size on (struct DevicePreviewRatios + 0xf364). */
struct print_photo {
    unsigned short width, height;
    unsigned char unknown_04[0x14];
    unsigned char turns; /* clockwise quarter turns that make the photo upright */
};
#define PHOTO ((const struct print_photo *)X70MOD_INSTAX_PRINT_PHOTO)

/* struct DevicePreviewRequest: stock's scaler, on Y0 Y1 Cb Cr pictures. */
struct scale_request {
    unsigned char *source;
    void *destination;
    unsigned int work, work_bytes;
    unsigned int crop_width, crop_height, output_width, output_height, stride, scaled_width;
    unsigned short unknown_28, border_top, border_left, border_right;
    unsigned int unknown_30;
    void (*completed)(int error);
};
_Static_assert(sizeof(struct scale_request) == 0x38, "stock scale request");

struct network_timeout { int seconds; unsigned int microseconds; };

void wait_network_test_object(void);
void release_network_test_object(void);
void initialize_network_test_seed(void);
int open_network_test_target_socket(void);
int netx_close_socket(int socket);
int send_network_socket_data(int socket, const void *data, unsigned int size, int flags);
int receive_network_test_with_timeout(int socket, void *data, unsigned int size, int flags, int milliseconds);
int select_network_socket_sets(int limit, unsigned int *readable, unsigned int *writable, unsigned int *failed,
                               const struct network_timeout *timeout);
int select_network_test_mode(int socket, int password, int reserved, int *status);
int query_network_test_mode(int password, unsigned int *film, unsigned int *status);
int transfer_network_test_blob(int password, unsigned int data, int size, int *poll_delay, int *status);
void dispatch_delay_ticks(int milliseconds);
void sequence_handler_0135cb78(const void *request);

int device_parse_identifier(void);
void device_request_pair(int error);
void device_pixel_report(int error);
int device_format_is_supported(void);
int device_apply_preview_pixel_levels(void);
void device_prepare_jpeg_preview(void);
void device_submit_preview_request(void);
int device_secondary_begin_preview(void);
int device_open_identifier_resource(void);
int playback_validate_four_digit_key(const unsigned char *text);

enum { TIMEOUT_MS = 10000, ERROR_COMMUNICATION = 5, ERROR_NO_FILM = 6, ERROR_PRINTER = 7 };

/* Where stock's print puts its turned picture: playback's 16 MB file buffer,
 * past the 12 MB a file may fill. Stock loads no address between here and the
 * buffer's end. */
#define BUFFER (X70MOD_PLAYBACK_BUFFERS_FILE + 0xcaf920u)
_Static_assert(BUFFER + FM_InstaxPrintBuffer_BYTES <= X70MOD_PLAYBACK_BUFFERS_FILE + 0xff0000u,
               "square print past the file buffer");

unsigned char *FM_InstaxPrintPlatform_buffer(void)
{
    return (unsigned char *)BUFFER;
}

int FM_InstaxPrintPlatform_open(void)
{
    wait_network_test_object();
    initialize_network_test_seed();
    return open_network_test_target_socket();
}

int FM_InstaxPrintPlatform_reopen(int socket, int milliseconds)
{
    netx_close_socket(socket);
    dispatch_delay_ticks(milliseconds);
    return open_network_test_target_socket();
}

void FM_InstaxPrintPlatform_close(int socket)
{
    if (socket != -1) netx_close_socket(socket);
    release_network_test_object();
}

int FM_InstaxPrintPlatform_password(void)
{
    return device_parse_identifier();
}

unsigned int FM_InstaxPrintPlatform_session(void)
{
    return *(volatile const unsigned int *)X70MOD_INSTAX_PRINT_SESSION;
}

int FM_InstaxPrintPlatform_send(int socket, const unsigned char *data, int size)
{
    const struct network_timeout timeout = {TIMEOUT_MS / 1000, 0};
    while (size > 0) {
        unsigned int writable[2] = {0, 0};
        writable[socket >> 5] = 1u << (socket & 31);
        if (select_network_socket_sets(socket + 1, 0, writable, 0, &timeout) < 1) return 0;
        const int sent = send_network_socket_data(socket, data, (unsigned int)size, 0);
        if (sent < 1) return 0;
        data += sent;
        size -= sent;
    }
    return 1;
}

int FM_InstaxPrintPlatform_receive(int socket, unsigned char *data, int size, int milliseconds)
{
    while (size > 0) {
        const int count = receive_network_test_with_timeout(socket, data, (unsigned int)size, 0, milliseconds);
        if (count < 1) return 0;
        data += count;
        size -= count;
    }
    return 1;
}

int FM_InstaxPrintPlatform_reserve(int socket, int password, int reserved, int *status)
{
    return select_network_test_mode(socket, password, reserved, status) == 0;
}

void FM_InstaxPrintPlatform_sleep(int milliseconds)
{
    dispatch_delay_ticks(milliseconds);
}

/* Stock's film question, asked once the camera has joined and before it
 * shows the picture. A printer that answered it is asked what it is. */
static int joined(int password, unsigned int *film, unsigned int *status)
{
    const int result = query_network_test_mode(password, film, status);
    if (result == 0) FM_InstaxPrint_identify(password);
    return result;
}
FM_HOOK_CALL(playback_validate_four_digit_key, query_network_test_mode, 1, joined);

static int square(void)
{
    return FM_InstaxPrint_path() == FM_InstaxPrintPath_SQUARE;
}

/* Bytes from the photo's first pixel to a crop's. */
static int crop_offset(const struct scale_request *request, int x, int y)
{
    return 2 * (y * (int)request->stride + x);
}

static int centered(int size, int crop)
{
    return crop < size ? (size - crop) / 2 : 0;
}

static void scale(const void *stock_request)
{
    struct scale_request request = *(const struct scale_request *)stock_request;
    const enum FM_InstaxPrintPath path = FM_InstaxPrint_begin();
    if (path == FM_InstaxPrintPath_FAIL) {
        request.completed(-1);
        return;
    }
    if (path == FM_InstaxPrintPath_SQUARE) {
        const int width = PHOTO->width, height = PHOTO->height;
        const struct FM_InstaxShareCrop crop = FM_InstaxShare_squareCrop(width, height);
        request.source += crop_offset(&request, crop.x, crop.y) -
                          crop_offset(&request, centered(width, (int)request.crop_width),
                                      centered(height, (int)request.crop_height));
        request.crop_width = request.crop_height = (unsigned int)crop.side;
        request.output_width = request.output_height = request.scaled_width = FM_InstaxShareSquare_SIDE;
        request.destination = (void *)BUFFER;
    }
    sequence_handler_0135cb78(&request);
}
FM_HOOK_CALL(device_submit_preview_request, sequence_handler_0135cb78, 1, scale);

/* A square print reads its rows turned instead. */
static int needs_turn(void)
{
    return square() ? 0 : device_format_is_supported();
}
FM_HOOK_CALL(device_secondary_begin_preview, device_format_is_supported, 1, needs_turn);

/* The film and status check that starts stock's level step. */
static int check_printer(void)
{
    unsigned int film = 0, status = 0;
    int error = 0;
    if (!square()) return device_apply_preview_pixel_levels();
    if (query_network_test_mode(device_parse_identifier(), &film, &status) != 0) error = ERROR_COMMUNICATION;
    else if (film == 0) error = ERROR_NO_FILM;
    else if (status == 0xa0 || status == 0xa3 || status == 0xa4) error = ERROR_PRINTER;
    else if (status != 0) error = ERROR_COMMUNICATION;
    if (error) device_pixel_report(error);
    return !error;
}
FM_HOOK_CALL(device_secondary_begin_preview, device_apply_preview_pixel_levels, 1, check_printer);

static void encode(void)
{
    if (square()) device_request_pair(0); /* what a finished JPEG posts */
    else device_prepare_jpeg_preview();
}
FM_HOOK_CALL(device_secondary_begin_preview, device_prepare_jpeg_preview, 1, encode);

static int send_print(int password, unsigned int data, int size, int *poll_delay, int *status)
{
    if (!square()) return transfer_network_test_blob(password, data, size, poll_delay, status);
    return FM_InstaxPrint_sendSquare(PHOTO->turns, poll_delay, status) ? 0 : -255;
}
FM_HOOK_CALL(device_open_identifier_resource, transfer_network_test_blob, 1, send_print);
