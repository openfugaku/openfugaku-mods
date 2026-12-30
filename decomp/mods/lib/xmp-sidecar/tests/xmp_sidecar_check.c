/* Host checks for lib/xmp-sidecar: crop-only bytes identical to raw_crop_xmp,
 * marks encode, decode round trips and strict FOREIGN/ABSENT handling. */
#include "fm_xmp_sidecar.h"
#include "raw_crop_xmp.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                 \
    do {                                                                 \
        if (!(condition)) {                                              \
            printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                    \
        }                                                                \
    } while (0)

static const char round4_xpan[] =
    "<?xpacket begin=\"\xef\xbb\xbf\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n"
    "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
    "<rdf:Description rdf:about=\"\" xmlns:crs=\"http://ns.adobe.com/camera-raw-settings/1.0/\" "
    "crs:Version=\"16.0\" crs:ProcessVersion=\"15.4\" crs:HasSettings=\"True\" crs:CropTop=\"0.223039\" "
    "crs:CropLeft=\"0.000000\" crs:CropBottom=\"0.776961\" crs:CropRight=\"1.000000\" crs:CropAngle=\"0\" "
    "crs:CropConstrainToWarp=\"0\" crs:HasCrop=\"True\" crs:AlreadyApplied=\"False\"/></rdf:RDF></x:xmpmeta>\n"
    "<?xpacket end=\"w\"?>\n";

struct aspect_case {
    const char *name;
    unsigned int left, top, right, bottom;
    const char *edges[4];
};

static const struct aspect_case aspects[] = {
    {"47:20", 0, 590, 4896, 2674, {"0.180760", "0.000000", "0.819240", "1.000000"}},
    {"65:24", 0, 728, 4896, 2536, {"0.223039", "0.000000", "0.776961", "1.000000"}},
    {"17:6", 0, 768, 4896, 2496, {"0.235294", "0.000000", "0.764706", "1.000000"}},
    {"16:9", 0, 254, 4896, 3008, {"0.077819", "0.000000", "0.921569", "1.000000"}},
    {"1:1", 816, 0, 4080, 3264, {"0.000000", "0.166667", "1.000000", "0.833333"}},
    {"4:3", 272, 0, 4624, 3264, {"0.000000", "0.055556", "1.000000", "0.944444"}},
    {"5:4", 408, 0, 4488, 3264, {"0.000000", "0.083333", "1.000000", "0.916667"}},
    {"7:6", 544, 0, 4352, 3264, {"0.000000", "0.111111", "1.000000", "0.888889"}},
};

static int checks_crop_only(void)
{
    char expected[1024], encoded[1024];
    unsigned int i, j;
    for (i = 0; i < sizeof aspects / sizeof aspects[0]; ++i) {
        struct FM_crop_rectangle r;
        struct FM_XmpSidecar s;
        int n, m;
        r.left = (unsigned short)aspects[i].left;
        r.top = (unsigned short)aspects[i].top;
        r.right = (unsigned short)aspects[i].right;
        r.bottom = (unsigned short)aspects[i].bottom;
        r.width = 4896;
        r.height = 3264;
        n = raw_crop_xmp(expected, &r);
        CHECK(n == 544);
        FM_XmpSidecar_clear(&s);
        CHECK(FM_XmpSidecar_setCrop(&s, &r) == 0);
        for (j = 0; j < 4; ++j) CHECK(!strcmp(s.crop[j], aspects[i].edges[j]));
        CHECK(s.pick == 0 && s.rating == 0 && s.captured == 0);
        m = FM_XmpSidecar_encode(&s, encoded, sizeof encoded);
        CHECK(m == n && !memcmp(encoded, expected, (size_t)n));
        CHECK(m == (int)sizeof round4_xpan - 1);
        if (!strcmp(aspects[i].name, "65:24")) CHECK(!memcmp(encoded, round4_xpan, (size_t)m));
    }
    return 0;
}

static int checks_setcrop_rounding_and_bounds(void)
{
    struct FM_crop_rectangle r;
    struct FM_XmpSidecar s;
    char encoded[1024];
    /* 35mm window (3920 x 2612) inside 4896 x 3264, then 65:24 inside it. */
    r.left = 488; r.top = 604; r.right = 4408; r.bottom = 2052;
    r.width = 4896; r.height = 3264;
    FM_XmpSidecar_clear(&s);
    CHECK(FM_XmpSidecar_setCrop(&s, &r) == 0);
    CHECK(!strcmp(s.crop[1], "0.099673"));
    r.left = 0; r.top = 0; r.right = 4897; r.bottom = 3264;
    CHECK(FM_XmpSidecar_setCrop(&s, &r) == -1);
    CHECK(!s.has_crop);
    r.left = 0; r.top = 0; r.right = 0; r.bottom = 0; r.width = 0; r.height = 3264;
    CHECK(FM_XmpSidecar_setCrop(&s, &r) == -1);
    FM_XmpSidecar_clear(&s);
    CHECK(FM_XmpSidecar_encode(&s, encoded, sizeof encoded) == 0);
    CHECK(FM_XmpSidecar_encode(NULL, encoded, sizeof encoded) == -1);
    return 0;
}

static int checks_marks_encode(void)
{
    struct FM_XmpSidecar s;
    char out[1024];
    int pick, rating, n;
    for (pick = -1; pick <= 1; ++pick) {
        for (rating = 0; rating <= 5; ++rating) {
            const char *names = " xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\""
                " xmlns:xmpDM=\"http://ns.adobe.com/xmp/1.0/DynamicMedia/\""
                " xmlns:fm=\"urn:fujimod:playback:1\"";
            FM_XmpSidecar_clear(&s);
            s.pick = (int8_t)pick;
            s.rating = (uint8_t)rating;
            s.captured = 1700000000u;
            n = FM_XmpSidecar_encode(&s, out, sizeof out);
            if (!pick && !rating) {
                CHECK(n == 0);
                continue;
            }
            CHECK(n > 0 && (unsigned int)n < sizeof out);
            out[n] = 0;
            CHECK(!strstr(out, "xmlns:crs") && !strstr(out, "crs:"));
            CHECK(strstr(out, names) != NULL);
            CHECK(strstr(out, "><rdf:RDF") != NULL);
            if (rating > 0) {
                char attr[32];
                snprintf(attr, sizeof attr, " xmp:Rating=\"%d\"", rating);
                CHECK(strstr(out, attr) != NULL);
            } else {
                CHECK(!strstr(out, "xmp:Rating="));
            }
            if (pick > 0) {
                CHECK(strstr(out, " xmpDM:pick=\"1\" xmpDM:good=\"True\"") != NULL);
            } else if (pick < 0) {
                CHECK(strstr(out, " xmpDM:pick=\"-1\" xmpDM:good=\"False\"") != NULL);
            } else {
                CHECK(!strstr(out, "xmpDM:pick=") && !strstr(out, "xmpDM:good="));
            }
            CHECK(strstr(out, " fm:Captured=\"1700000000\"") != NULL);
            /* Namespaces precede rating, pick/good, captured in this order. */
            {
                const char *p1 = strstr(out, "xmlns:xmp=");
                const char *p4 = strstr(out, " fm:Captured=");
                CHECK(p1 && p4 && p1 < p4);
                if (rating > 0) CHECK(strstr(out, " xmp:Rating=") < strstr(out, " fm:Captured="));
                if (pick) CHECK(strstr(out, " xmpDM:pick=") < p4);
                if (rating > 0 && pick) CHECK(strstr(out, " xmp:Rating=") < strstr(out, " xmpDM:pick="));
            }
            CHECK(strstr(out, "/></rdf:RDF></x:xmpmeta>\n<?xpacket end=\"w\"?>\n") != NULL);
        }
    }
    return 0;
}

static int checks_encode_capacity_and_invalid(void)
{
    struct FM_XmpSidecar s;
    struct FM_crop_rectangle r;
    char out[1024];
    char small[700];
    int n;
    FM_XmpSidecar_clear(&s);
    r.left = 0; r.top = 728; r.right = 4896; r.bottom = 2536; r.width = 4896; r.height = 3264;
    CHECK(FM_XmpSidecar_setCrop(&s, &r) == 0);
    s.pick = 1; s.rating = 5; s.captured = 0xffffffffu;
    n = FM_XmpSidecar_encode(&s, out, sizeof out);
    CHECK(n > 544 && n < 1024);
    CHECK(FM_XmpSidecar_encode(&s, out, (unsigned int)n) == n);
    CHECK(FM_XmpSidecar_encode(&s, out, (unsigned int)n - 1) == -1);
    memset(small, 0x55, sizeof small);
    CHECK(FM_XmpSidecar_encode(&s, small, 16) == -1);
    s.pick = 2;
    CHECK(FM_XmpSidecar_encode(&s, out, sizeof out) == -1);
    s.pick = 1; s.rating = 6;
    CHECK(FM_XmpSidecar_encode(&s, out, sizeof out) == -1);
    s.rating = 3; s.has_crop = 1; s.crop[0][7] = 'x';
    CHECK(FM_XmpSidecar_encode(&s, out, sizeof out) == -1);
    return 0;
}

static int checks_decode_round_trip(void)
{
    struct FM_XmpSidecar s, d;
    struct FM_crop_rectangle r;
    char out[1024];
    int pick, rating, ci;
    static const uint32_t captures[] = {0u, 1u, 1700000000u, 0xffffffffu};
    static const struct aspect_case *cases = aspects;
    r.left = 0; r.top = 728; r.right = 4896; r.bottom = 2536; r.width = 4896; r.height = 3264;
    for (ci = 0; ci < 2; ++ci) {
        for (pick = -1; pick <= 1; ++pick) {
            for (rating = 0; rating <= 5; ++rating) {
                unsigned int k;
                for (k = 0; k < sizeof captures / sizeof captures[0]; ++k) {
                    int n;
                    FM_XmpSidecar_clear(&s);
                    if (ci) {
                        r.left = (unsigned short)cases[1].left;
                        r.top = (unsigned short)cases[1].top;
                        r.right = (unsigned short)cases[1].right;
                        r.bottom = (unsigned short)cases[1].bottom;
                        r.width = 4896; r.height = 3264;
                        CHECK(FM_XmpSidecar_setCrop(&s, &r) == 0);
                    }
                    s.pick = (int8_t)pick;
                    s.rating = (uint8_t)rating;
                    s.captured = captures[k];
                    n = FM_XmpSidecar_encode(&s, out, sizeof out);
                    if (!ci && !pick && !rating) {
                        CHECK(n == 0);
                        continue;
                    }
                    CHECK(n > 0);
                    FM_XmpSidecar_clear(&d);
                    d.pick = 77;
                    CHECK(FM_XmpSidecar_decode(out, (unsigned int)n, &d) == FM_XMP_SIDECAR_OURS);
                    CHECK(d.has_crop == s.has_crop && d.pick == s.pick && d.rating == s.rating &&
                          d.captured == ((pick || rating) ? s.captured : 0u));
                    if (ci) {
                        int j;
                        for (j = 0; j < 4; ++j) CHECK(!strcmp(d.crop[j], s.crop[j]));
                    }
                    {
                        char again[1024];
                        int m = FM_XmpSidecar_encode(&d, again, sizeof again);
                        CHECK(m == n && !memcmp(again, out, (size_t)n));
                    }
                }
            }
        }
    }
    return 0;
}

static int decode_is(const char *text, unsigned int length, int want)
{
    struct FM_XmpSidecar d;
    FM_XmpSidecar_clear(&d);
    d.rating = 9;
    if (FM_XmpSidecar_decode(text, length, &d) != want) return 0;
    if (want != FM_XMP_SIDECAR_OURS && (d.has_crop || d.pick || d.rating || d.captured)) return 0;
    return 1;
}

static int checks_decode_foreign(void)
{
    struct FM_XmpSidecar s;
    struct FM_crop_rectangle r;
    /* The encoder writes no NUL; zeroed buffers let strstr and strlen stop. */
    char crop_packet[1024] = {0}, mark_packet[1024] = {0}, copy[1024] = {0}, bad[2200];
    int cn, mn;
    FM_XmpSidecar_clear(&s);
    r.left = 0; r.top = 728; r.right = 4896; r.bottom = 2536; r.width = 4896; r.height = 3264;
    CHECK(FM_XmpSidecar_setCrop(&s, &r) == 0);
    cn = FM_XmpSidecar_encode(&s, crop_packet, sizeof crop_packet);
    CHECK(cn == 544);
    s.pick = 1; s.rating = 3; s.captured = 1700000000u;
    mn = FM_XmpSidecar_encode(&s, mark_packet, sizeof mark_packet);
    CHECK(mn > 544);
    CHECK(decode_is("", 0, FM_XMP_SIDECAR_ABSENT));
    CHECK(decode_is(NULL, 0, FM_XMP_SIDECAR_ABSENT));
    CHECK(decode_is(NULL, 5, FM_XMP_SIDECAR_FOREIGN));
    CHECK(decode_is(crop_packet, (unsigned int)cn, FM_XMP_SIDECAR_OURS));
    CHECK(decode_is(mark_packet, (unsigned int)mn, FM_XMP_SIDECAR_OURS));

    /* An extra attribute, in both the crop and the marks packet. */
    {
        const char *attr = " xmp:Label=\"X\"";
        const char *packets[2] = { crop_packet, mark_packet };
        int sizes[2] = { cn, mn };
        unsigned int k;
        for (k = 0; k < 2; ++k) {
            const char *slash = strstr(packets[k], "/>");
            size_t head_len;
            CHECK(slash != NULL);
            head_len = (size_t)(slash - packets[k]);
            memcpy(copy, packets[k], head_len);
            memcpy(copy + head_len, attr, strlen(attr));
            memcpy(copy + head_len + strlen(attr), slash, (size_t)(sizes[k] - head_len));
            CHECK(decode_is(copy, (unsigned int)sizes[k] + (unsigned int)strlen(attr),
                            FM_XMP_SIDECAR_FOREIGN));
        }
    }
    /* A child element instead of a self-closing description, keeping the rest. */
    {
        const char *slash = strstr(mark_packet, "/>");
        const char *child = "><xmp:Label>X</xmp:Label></rdf:Description>";
        const char *after = slash + 2;
        size_t head_len = (size_t)(slash - mark_packet);
        unsigned int total;
        memcpy(copy, mark_packet, head_len);
        memcpy(copy + head_len, child, strlen(child));
        memcpy(copy + head_len + strlen(child), after, strlen(after));
        total = (unsigned int)(head_len + strlen(child) + strlen(after));
        CHECK(decode_is(copy, total, FM_XMP_SIDECAR_FOREIGN));
    }
    /* Broken packets: head, tail, edges, pick/good, rating, captured. */
    memcpy(copy, mark_packet, (size_t)mn);
    copy[0] = 'X';
    CHECK(decode_is(copy, (unsigned int)mn, FM_XMP_SIDECAR_FOREIGN));
    memcpy(copy, mark_packet, (size_t)mn);
    copy[mn - 1] = 'X';
    CHECK(decode_is(copy, (unsigned int)mn, FM_XMP_SIDECAR_FOREIGN));
    CHECK(decode_is(mark_packet, (unsigned int)mn - 1, FM_XMP_SIDECAR_FOREIGN));
    memcpy(copy, mark_packet, (size_t)mn);
    {
        char *p = strstr(copy, "CropTop=\"0.223039\"");
        CHECK(p != NULL);
        p[13] = '?';
        CHECK(decode_is(copy, (unsigned int)mn, FM_XMP_SIDECAR_FOREIGN));
        p[13] = '9';
        CHECK(decode_is(copy, (unsigned int)mn, FM_XMP_SIDECAR_OURS));
        /* A seven-character edge shifts the packet: not OURS. */
        memmove(p + 12, p + 13, strlen(p + 13) + 1);
        CHECK(decode_is(copy, (unsigned int)mn - 1, FM_XMP_SIDECAR_FOREIGN));
    }
    memcpy(copy, mark_packet, (size_t)mn);
    {
        char *p = strstr(copy, "xmpDM:good=\"True\"");
        CHECK(p != NULL);
        memcpy(p, "xmpDM:good=\"Fals\"", 18);
        CHECK(decode_is(copy, (unsigned int)mn, FM_XMP_SIDECAR_FOREIGN));
    }
    memcpy(copy, mark_packet, (size_t)mn);
    {
        char *p = strstr(copy, "xmp:Rating=\"3\"");
        CHECK(p != NULL);
        p[12] = '0';
        CHECK(decode_is(copy, (unsigned int)mn, FM_XMP_SIDECAR_FOREIGN));
        p[12] = 'x';
        CHECK(decode_is(copy, (unsigned int)mn, FM_XMP_SIDECAR_FOREIGN));
    }
    memcpy(copy, mark_packet, (size_t)mn);
    {
        char *p = strstr(copy, "fm:Captured=\"1700000000\"");
        CHECK(p != NULL);
        p[13] = 'x';
        CHECK(decode_is(copy, (unsigned int)mn, FM_XMP_SIDECAR_FOREIGN));
    }
    /* Namespaces present with no marks at all (only the marks packet has them). */
    {
        char only[1024] = {0};
        char *p;
        int n;
        memcpy(only, mark_packet, (size_t)mn);
        p = strstr(only, " xmp:Rating=\"3\"");
        CHECK(p != NULL);
        memmove(p, p + strlen(" xmp:Rating=\"3\""),
                strlen(p + strlen(" xmp:Rating=\"3\"")) + 1);
        n = mn - (int)strlen(" xmp:Rating=\"3\"");
        p = strstr(only, " xmpDM:pick=\"1\" xmpDM:good=\"True\"");
        CHECK(p != NULL);
        memmove(p, p + strlen(" xmpDM:pick=\"1\" xmpDM:good=\"True\""),
                strlen(p + strlen(" xmpDM:pick=\"1\" xmpDM:good=\"True\"")) + 1);
        n -= (int)strlen(" xmpDM:pick=\"1\" xmpDM:good=\"True\"");
        CHECK(decode_is(only, (unsigned int)n, FM_XMP_SIDECAR_FOREIGN));
    }
    /* A rating-only file without fm:Captured. */
    {
        struct FM_XmpSidecar m;
        char only[1024] = {0};
        char *p;
        int n;
        FM_XmpSidecar_clear(&m);
        m.rating = 2; m.captured = 5;
        n = FM_XmpSidecar_encode(&m, only, sizeof only);
        CHECK(n > 0);
        p = strstr(only, " fm:Captured=\"5\"");
        CHECK(p != NULL);
        *p = 0;
        CHECK(decode_is(only, (unsigned int)strlen(only), FM_XMP_SIDECAR_FOREIGN));
        FM_XmpSidecar_clear(&m);
        m.pick = -1; m.captured = 5;
        n = FM_XmpSidecar_encode(&m, only, sizeof only);
        CHECK(n > 0);
        CHECK(decode_is(only, (unsigned int)n, FM_XMP_SIDECAR_OURS));
    }
    /* Fields in another order (composer order is rating, pick/good, captured). */
    {
        const char *mark =
            " xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\""
            " xmlns:xmpDM=\"http://ns.adobe.com/xmp/1.0/DynamicMedia/\""
            " xmlns:fm=\"urn:fujimod:playback:1\""
            " fm:Captured=\"5\" xmpDM:pick=\"1\" xmpDM:good=\"True\" xmp:Rating=\"3\"";
        int pn = snprintf(copy, sizeof copy,
            "<?xpacket begin=\"\xef\xbb\xbf\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n"
            "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
            "<rdf:Description rdf:about=\"\"%s/></rdf:RDF></x:xmpmeta>\n<?xpacket end=\"w\"?>\n", mark);
        CHECK(pn > 0);
        CHECK(decode_is(copy, (unsigned int)pn, FM_XMP_SIDECAR_FOREIGN));
    }
    /* Other layouts: CRLF packet, empty description, bare description. */
    {
        const char *bad_packets[] = {
            "<?xpacket begin=\"\xef\xbb\xbf\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\r\n"
                "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
                "<rdf:Description rdf:about=\"\"/></rdf:RDF></x:xmpmeta>\r\n<?xpacket end=\"w\"?>\r\n",
            "<?xpacket begin=\"\xef\xbb\xbf\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n"
                "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
                "<rdf:Description rdf:about=\"\"/></rdf:RDF></x:xmpmeta>\n<?xpacket end=\"w\"?>\n",
            "<rdf:Description rdf:about=\"\"/>",
        };
        unsigned int i;
        for (i = 0; i < sizeof bad_packets / sizeof bad_packets[0]; ++i)
            CHECK(decode_is(bad_packets[i], (unsigned int)strlen(bad_packets[i]),
                            FM_XMP_SIDECAR_FOREIGN));
    }
    /* A file with trailing bytes, and one longer than the read buffer. */
    {
        memcpy(bad, crop_packet, (size_t)cn);
        memset(bad + cn, ' ', 16);
        CHECK(decode_is(bad, (unsigned int)cn + 16, FM_XMP_SIDECAR_FOREIGN));
        memset(bad, ' ', sizeof bad);
        memcpy(bad, crop_packet, (size_t)cn);
        CHECK(decode_is(bad, 2048, FM_XMP_SIDECAR_FOREIGN));
        CHECK(decode_is(bad, FM_XMP_SIDECAR_MAX + 1, FM_XMP_SIDECAR_FOREIGN));
    }
    return 0;
}

int main(void)
{
    int (*checks[])(void) = {
        checks_crop_only, checks_setcrop_rounding_and_bounds, checks_marks_encode,
        checks_encode_capacity_and_invalid, checks_decode_round_trip, checks_decode_foreign,
    };
    unsigned int i;
    for (i = 0; i < sizeof checks / sizeof checks[0]; ++i) {
        if (checks[i]()) { printf("xmp_sidecar_check: FAILED at %u\n", i + 1); return 1; }
    }
    printf("xmp_sidecar_check: ok\n");
    return 0;
}
