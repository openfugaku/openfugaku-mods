/* The sidecar text. Only the four crop edges vary, and each is always eight
 * characters ("0.223039"), so every file is exactly RAW_CROP_XMP_BYTES. The
 * packet is byte for byte one Lightroom was seen to read: same namespaces,
 * attribute order, BOM and line ends. No camera dependencies, so
 * tests/test_xmp.py compiles this file on the host.
 */
#include "raw_crop_xmp.h"

static const char xmp_head[] =
    "<?xpacket begin=\"\xef\xbb\xbf\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n"
    "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
    "<rdf:Description rdf:about=\"\" xmlns:crs=\"http://ns.adobe.com/camera-raw-settings/1.0/\" "
    "crs:Version=\"16.0\" crs:ProcessVersion=\"15.4\" crs:HasSettings=\"True\" crs:CropTop=\"";
static const char *const xmp_between[] = {
    "\" crs:CropLeft=\"", "\" crs:CropBottom=\"", "\" crs:CropRight=\"",
};
static const char xmp_tail[] =
    "\" crs:CropAngle=\"0\" crs:CropConstrainToWarp=\"0\" crs:HasCrop=\"True\" crs:AlreadyApplied=\"False\"/>"
    "</rdf:RDF></x:xmpmeta>\n<?xpacket end=\"w\"?>\n";

static char *xmp_copy(char *out, const char *text)
{
    while (*text) *out++ = *text++;
    return out;
}

/* n/d (n <= d) rounded to six decimals, "0.dddddd" or "1.000000". Two
 * 32-bit steps give the exact rounding of n * 10^6 / d for d < 4,294,967. */
static char *xmp_fraction(char *out, unsigned int n, unsigned int d)
{
    unsigned int whole = n >= d, rest = whole ? 0 : n, part, digits, i;
    part = rest * 1000u;
    digits = part / d * 1000u + ((part % d) * 1000u + d / 2) / d;
    if (digits >= 1000000u) { whole = 1; digits = 0; }
    out[0] = (char)('0' + whole);
    out[1] = '.';
    for (i = 7; i >= 2; --i) { out[i] = (char)('0' + digits % 10); digits /= 10; }
    return out + 8;
}

int raw_crop_xmp(char *out, const struct FM_crop_rectangle *crop)
{
    const unsigned int edge[4] = { crop->top, crop->left, crop->bottom, crop->right };
    const unsigned int size[4] = { crop->height, crop->width, crop->height, crop->width };
    char *cursor = xmp_copy(out, xmp_head);
    unsigned int i;
    for (i = 0; i < 4; ++i) {
        if (!size[i] || edge[i] > size[i]) return -1;
        if (i) cursor = xmp_copy(cursor, xmp_between[i - 1]);
        cursor = xmp_fraction(cursor, edge[i], size[i]);
    }
    cursor = xmp_copy(cursor, xmp_tail);
    return (int)(cursor - out);
}
