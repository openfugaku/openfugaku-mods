#ifndef FUJIMOD_BUG_REPORT_LINK_MEMORY_H
#define FUJIMOD_BUG_REPORT_LINK_MEMORY_H
#include "report.h"
#include "generated/link.h"
#include "x70_qrcode.h"
/* qr comes first: walkthroughs read the code at the lease's start. */
struct report_link_memory {
    uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(40)],scratch[qrcodegen_BUFFER_LEN_FOR_VERSION(40)];
    char url[REPORT_URL_BYTES];
    unsigned char inline_bytes[REPORT_INLINE_BYTES];
    char json[3072];
    report_link_t link;
};
#endif
