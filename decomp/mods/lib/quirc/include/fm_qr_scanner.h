#ifndef FM_QR_SCANNER_H
#define FM_QR_SCANNER_H

#include <stddef.h>
#include <stdint.h>

struct FM_QrScanner;

/* The scanner's one large buffer, two bytes for each pixel. Its upper half
 * holds the luma frame until detection replaces it with region labels. */
#define FM_QR_SCANNER_PIXEL_BYTES(width, height) ((size_t)(width) * (size_t)(height) * 2u)

/* Allocate once when scanner mode starts. pixels is the caller's, 2-byte
 * aligned, and stays the caller's after destroy. */
struct FM_QrScanner *FM_QrScanner_create(int width, int height, void *pixels);
void FM_QrScanner_destroy(struct FM_QrScanner *scanner);

/* Return the writable, tightly packed buffer for one luma frame.
 * Detection overwrites it. */
uint8_t *FM_QrScanner_begin(struct FM_QrScanner *scanner);

/* After detection, call read once for each candidate. */
int FM_QrScanner_detect(struct FM_QrScanner *scanner);

/* Payload remains valid until the next read or destruction. */
const uint8_t *FM_QrScanner_read(struct FM_QrScanner *scanner, int index,
                                size_t *length);

#endif
