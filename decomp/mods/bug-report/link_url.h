#ifndef FM_REPORT_LINK_URL_H
#define FM_REPORT_LINK_URL_H

#include "fm_base64url.h"

#include <string.h>
#include "report.h"
#include "generated/link.h"
#include "x70_json.h"


/* inline_bytes, when given, holds the report_bytes archive to carry in the link. */
static inline int report_link_url(report_link_t *link, char *scratch, unsigned int capacity,
                                  unsigned int file_api, const unsigned char *inline_bytes,
                                  char *url, unsigned int url_capacity)
{
    static const char prefix[] = "https://fujimod.com/bug#?report=";
    struct x70_json_writer writer = X70_JSON_WRITER(scratch, capacity);
    int length;

    json_defaults_report_link(link);
    link->v = 1;
    memcpy(link->b, report_commit, 8);
    link->b[8] = 0;
    memcpy(link->r, report_path + strlen(report_path) - 11, 7);
    link->r[7] = 0;
    link->n = report_bytes;
    report_hex(link->f, file_api);
    if (inline_bytes) FM_Base64Url_encode(link->a, inline_bytes, report_bytes);
    if (json_emit_report_link(link, 0, &writer) < 0) return 0;
    length = x70_json_finish(&writer);
    if (length < 0 || ((unsigned int)length + 2) / 3 * 4 + sizeof prefix >= url_capacity)
        return 0;
    strcpy(url, prefix);
    FM_Base64Url_encode(url + sizeof prefix - 1, scratch, length);
    return 1;
}

#endif
