/* The XMP sidecar shared by RAW CROP FILE and playback: text encode/decode.
 * Plain C with no camera calls; the packet frame is the 544-byte round-4
 * packet of raw-crop-file/xmp.c, with the playback mark attributes appended
 * inside its rdf:Description. */
#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#include "fm_xmp_sidecar.h"

static const char head[] =
    "<?xpacket begin=\"\xef\xbb\xbf\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n"
    "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
    "<rdf:Description rdf:about=\"\"";
static const char crs_namespace[] =
    " xmlns:crs=\"http://ns.adobe.com/camera-raw-settings/1.0/\"";
static const char crs_version[] =
    " crs:Version=\"16.0\" crs:ProcessVersion=\"15.4\" crs:HasSettings=\"True\"";
static const char crs_tail[] =
    " crs:CropAngle=\"0\" crs:CropConstrainToWarp=\"0\" crs:HasCrop=\"True\" crs:AlreadyApplied=\"False\"";
static const char mark_namespaces[] =
    " xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\""
    " xmlns:xmpDM=\"http://ns.adobe.com/xmp/1.0/DynamicMedia/\""
    " xmlns:fm=\"urn:fujimod:playback:1\"";
static const char packet_tail[] =
    "/></rdf:RDF></x:xmpmeta>\n<?xpacket end=\"w\"?>\n";

static const char *const edge_name[4] = {
    " crs:CropTop=\"", " crs:CropLeft=\"", " crs:CropBottom=\"", " crs:CropRight=\"",
};

struct writer {
    char *out;
    unsigned int capacity;
    unsigned int length;
    int ok;
};

static void put_bytes(struct writer *w, const char *text, unsigned int size)
{
    unsigned int i;
    if (!w->ok || w->capacity - w->length < size) { w->ok = 0; return; }
    for (i = 0; i < size; ++i) w->out[w->length + i] = text[i];
    w->length += size;
}

static void put_text(struct writer *w, const char *text)
{
    unsigned int i = 0;
    while (text[i]) ++i;
    put_bytes(w, text, i);
}

static void put_decimal(struct writer *w, uint32_t value)
{
    char digits[10];
    unsigned int n = 0;
    do {
        digits[n++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (n) put_bytes(w, &digits[--n], 1);
}

static int edge_ok(const char *text)
{
    unsigned int i;
    if (!text) return 0;
    if (text[0] < '0' || text[0] > '9' || text[1] != '.') return 0;
    for (i = 2; i < 8; ++i)
        if (text[i] < '0' || text[i] > '9') return 0;
    return text[8] == 0;
}

void FM_XmpSidecar_clear(struct FM_XmpSidecar *sidecar)
{
    unsigned int i, j;
    if (!sidecar) return;
    sidecar->has_crop = 0;
    for (i = 0; i < 4; ++i) {
        for (j = 0; j < 9; ++j) sidecar->crop[i][j] = 0;
    }
    sidecar->pick = 0;
    sidecar->rating = 0;
    sidecar->captured = 0;
}

/* n/d (n <= d) rounded to six decimals, "0.dddddd" or "1.000000". Two
 * 32-bit steps give the exact rounding of n * 10^6 / d for d < 4,294,967. */
static int format_fraction(char *out, unsigned int n, unsigned int d)
{
    unsigned int whole = n >= d, rest = whole ? 0 : n, part, digits, i;
    part = rest * 1000u;
    digits = part / d * 1000u + ((part % d) * 1000u + d / 2) / d;
    if (digits >= 1000000u) { whole = 1; digits = 0; }
    out[0] = (char)('0' + whole);
    out[1] = '.';
    for (i = 7; i >= 2; --i) { out[i] = (char)('0' + digits % 10); digits /= 10; }
    out[8] = 0;
    return 0;
}

int FM_XmpSidecar_setCrop(struct FM_XmpSidecar *sidecar, const struct FM_crop_rectangle *crop)
{
    unsigned int edge[4], size[4];
    char texts[4][9];
    unsigned int i;
    if (!sidecar || !crop) return -1;
    edge[0] = crop->top; edge[1] = crop->left; edge[2] = crop->bottom; edge[3] = crop->right;
    size[0] = size[2] = crop->height;
    size[1] = size[3] = crop->width;
    for (i = 0; i < 4; ++i) {
        if (!size[i] || edge[i] > size[i]) { sidecar->has_crop = 0; return -1; }
    }
    for (i = 0; i < 4; ++i) format_fraction(texts[i], edge[i], size[i]);
    for (i = 0; i < 4; ++i) {
        unsigned int j;
        for (j = 0; j < 9; ++j) sidecar->crop[i][j] = texts[i][j];
    }
    sidecar->has_crop = 1;
    return 0;
}

int FM_XmpSidecar_encode(const struct FM_XmpSidecar *sidecar, char *out, unsigned int capacity)
{
    struct writer w;
    unsigned int i;
    int marks;
    if (!sidecar) return -1;
    if (sidecar->pick < -1 || sidecar->pick > 1 || sidecar->rating > 5) return -1;
    marks = sidecar->pick != 0 || sidecar->rating > 0;
    if (!sidecar->has_crop && !marks) return 0;
    if (!out) return -1;
    if (sidecar->has_crop) {
        for (i = 0; i < 4; ++i)
            if (!edge_ok(sidecar->crop[i])) return -1;
    }
    w.out = out;
    w.capacity = capacity;
    w.length = 0;
    w.ok = 1;
    put_text(&w, head);
    if (sidecar->has_crop) {
        put_text(&w, crs_namespace);
        put_text(&w, crs_version);
        for (i = 0; i < 4; ++i) {
            put_text(&w, edge_name[i]);
            put_bytes(&w, sidecar->crop[i], 8);
            put_bytes(&w, "\"", 1);
        }
        put_text(&w, crs_tail);
    }
    if (marks) {
        put_text(&w, mark_namespaces);
        if (sidecar->rating > 0) {
            put_text(&w, " xmp:Rating=\"");
            put_decimal(&w, sidecar->rating);
            put_bytes(&w, "\"", 1);
        }
        if (sidecar->pick != 0) {
            put_text(&w, sidecar->pick > 0 ? " xmpDM:pick=\"1\"" : " xmpDM:pick=\"-1\"");
            put_text(&w, sidecar->pick > 0 ? " xmpDM:good=\"True\"" : " xmpDM:good=\"False\"");
        }
        put_text(&w, " fm:Captured=\"");
        put_decimal(&w, sidecar->captured);
        put_bytes(&w, "\"", 1);
    }
    put_text(&w, packet_tail);
    if (!w.ok) return -1;
    return (int)w.length;
}

static int match_literal(const char *text, unsigned int length, unsigned int *cursor,
                         const char *literal)
{
    unsigned int i = 0;
    while (literal[i]) {
        if (*cursor + i >= length || text[*cursor + i] != literal[i]) return 0;
        ++i;
    }
    *cursor += i;
    return 1;
}

static int take_edge(const char *text, unsigned int length, unsigned int *cursor, char out[9])
{
    unsigned int i;
    if (length - *cursor < 8) return 0;
    for (i = 0; i < 8; ++i) out[i] = text[*cursor + i];
    out[8] = 0;
    if (!edge_ok(out)) return 0;
    *cursor += 8;
    return 1;
}

static int take_digit(const char *text, unsigned int length, unsigned int *cursor,
                      unsigned int low, unsigned int high, unsigned int *value)
{
    unsigned int digit;
    if (*cursor >= length) return 0;
    digit = (unsigned char)text[*cursor];
    if (digit < '0' + low || digit > '0' + high) return 0;
    *value = digit - '0';
    *cursor += 1;
    return 1;
}

static int take_uint32(const char *text, unsigned int length, unsigned int *cursor, uint32_t *value)
{
    uint32_t v = 0;
    unsigned int start = *cursor, n = 0;
    while (*cursor < length && text[*cursor] >= '0' && text[*cursor] <= '9') {
        unsigned int digit = (unsigned int)(text[*cursor] - '0');
        if (v > (0xffffffffu - digit) / 10u) return 0;
        v = v * 10u + digit;
        ++n;
        ++(*cursor);
    }
    if (!n || (n > 1 && text[start] == '0')) return 0;
    *value = v;
    return 1;
}

int FM_XmpSidecar_decode(const char *text, unsigned int length, struct FM_XmpSidecar *out)
{
    struct FM_XmpSidecar parsed;
    unsigned int cursor = 0, i, rating = 0, pick = 0;
    int have_crop = 0, have_marks = 0;
    uint32_t captured = 0;
    if (!out) return FM_XMP_SIDECAR_FOREIGN;
    FM_XmpSidecar_clear(out);
    if (length == 0) return FM_XMP_SIDECAR_ABSENT;
    if (!text || length > FM_XMP_SIDECAR_MAX) return FM_XMP_SIDECAR_FOREIGN;
    FM_XmpSidecar_clear(&parsed);
    if (!match_literal(text, length, &cursor, head)) return FM_XMP_SIDECAR_FOREIGN;
    if (match_literal(text, length, &cursor, crs_namespace)) {
        if (!match_literal(text, length, &cursor, crs_version)) return FM_XMP_SIDECAR_FOREIGN;
        for (i = 0; i < 4; ++i) {
            if (!match_literal(text, length, &cursor, edge_name[i])) return FM_XMP_SIDECAR_FOREIGN;
            if (!take_edge(text, length, &cursor, parsed.crop[i])) return FM_XMP_SIDECAR_FOREIGN;
            if (!match_literal(text, length, &cursor, "\"")) return FM_XMP_SIDECAR_FOREIGN;
        }
        if (!match_literal(text, length, &cursor, crs_tail)) return FM_XMP_SIDECAR_FOREIGN;
        have_crop = 1;
    }
    if (match_literal(text, length, &cursor, mark_namespaces)) {
        if (match_literal(text, length, &cursor, " xmp:Rating=\"")) {
            if (!take_digit(text, length, &cursor, 1, 5, &rating)) return FM_XMP_SIDECAR_FOREIGN;
            if (!match_literal(text, length, &cursor, "\"")) return FM_XMP_SIDECAR_FOREIGN;
        }
        if (match_literal(text, length, &cursor, " xmpDM:pick=\"")) {
            if (match_literal(text, length, &cursor, "1\"")) {
                pick = 1;
                if (!match_literal(text, length, &cursor, " xmpDM:good=\"True\"")) return FM_XMP_SIDECAR_FOREIGN;
            } else if (match_literal(text, length, &cursor, "-1\"")) {
                pick = -1;
                if (!match_literal(text, length, &cursor, " xmpDM:good=\"False\"")) return FM_XMP_SIDECAR_FOREIGN;
            } else {
                return FM_XMP_SIDECAR_FOREIGN;
            }
        }
        if (!rating && !pick) return FM_XMP_SIDECAR_FOREIGN;
        if (!match_literal(text, length, &cursor, " fm:Captured=\"")) return FM_XMP_SIDECAR_FOREIGN;
        if (!take_uint32(text, length, &cursor, &captured)) return FM_XMP_SIDECAR_FOREIGN;
        if (!match_literal(text, length, &cursor, "\"")) return FM_XMP_SIDECAR_FOREIGN;
        have_marks = 1;
    }
    if (!have_crop && !have_marks) return FM_XMP_SIDECAR_FOREIGN;
    if (!match_literal(text, length, &cursor, packet_tail)) return FM_XMP_SIDECAR_FOREIGN;
    if (cursor != length) return FM_XMP_SIDECAR_FOREIGN;
    parsed.has_crop = (uint8_t)have_crop;
    parsed.pick = (int8_t)pick;
    parsed.rating = (uint8_t)rating;
    parsed.captured = captured;
    *out = parsed;
    return FM_XMP_SIDECAR_OURS;
}
