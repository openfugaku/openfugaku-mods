#include "fm_qr_scanner.h"
#include "private/stdlib.h"
#include "../../../../repos/quirc/lib/quirc_internal.h"

_Static_assert(sizeof(quirc_pixel_t) == 2, "FM_QR_SCANNER_PIXEL_BYTES");

struct FM_QrScanner {
    struct quirc *detector;
    struct quirc_code code;
    struct quirc_data data;
};

/* quirc_resize would allocate the image beside the labels. quirc widens the
 * image into labels from the first pixel to the last. With the image in the
 * upper half, label i ends at byte 2i + 1, before pixel i + 1 at n + i + 1. */
static int attach(struct quirc *detector, int width, int height, void *pixels)
{
    size_t rows = (size_t)height * 2 / 3;   /* quirc_resize's bound */
    if (!rows)
        rows = 1;
    detector->flood_fill_vars = malloc(rows * sizeof(*detector->flood_fill_vars));
    if (!detector->flood_fill_vars)
        return -1;
    detector->num_flood_fill_vars = rows;
    detector->w = width;
    detector->h = height;
    detector->pixels = pixels;
    detector->image = (uint8_t *)pixels + (size_t)width * (size_t)height;
    return 0;
}

struct FM_QrScanner *FM_QrScanner_create(int width, int height, void *pixels)
{
    if (!pixels || width <= 0 || height <= 0 || width > 8192 || height > 8192)
        return NULL;

    struct FM_QrScanner *scanner = malloc(sizeof(*scanner));
    if (!scanner)
        return NULL;

    scanner->detector = quirc_new();
    if (!scanner->detector || attach(scanner->detector, width, height, pixels)) {
        FM_QrScanner_destroy(scanner);
        return NULL;
    }
    return scanner;
}

void FM_QrScanner_destroy(struct FM_QrScanner *scanner)
{
    if (!scanner)
        return;
    if (scanner->detector) {
        scanner->detector->pixels = NULL;
        scanner->detector->image = NULL;
        quirc_destroy(scanner->detector);
    }
    free(scanner);
}

uint8_t *FM_QrScanner_begin(struct FM_QrScanner *scanner)
{
    return quirc_begin(scanner->detector, NULL, NULL);
}

int FM_QrScanner_detect(struct FM_QrScanner *scanner)
{
    quirc_end(scanner->detector);
    return quirc_count(scanner->detector);
}

static quirc_decode_error_t decode(struct FM_QrScanner *scanner)
{
    quirc_decode_error_t status = quirc_decode(&scanner->code, &scanner->data);
    if (status == QUIRC_ERROR_DATA_ECC) {
        quirc_flip(&scanner->code);
        status = quirc_decode(&scanner->code, &scanner->data);
    }
    return status;
}

const uint8_t *FM_QrScanner_read(struct FM_QrScanner *scanner, int index,
                                size_t *length)
{
    *length = 0;
    if (index < 0 || index >= quirc_count(scanner->detector))
        return NULL;

    quirc_extract(scanner->detector, index, &scanner->code);
    if (decode(scanner) != QUIRC_SUCCESS)
        return NULL;
    *length = (size_t)scanner->data.payload_len;
    return scanner->data.payload;
}
