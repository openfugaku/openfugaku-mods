#include "fm_event.h"
#include "fm_jpeg_input.h"
#include "../../include/fm_exposure_added_photometry.h"
#include "../../include/target/fm_added_photometry_xpp.h"

enum { JPEG_HEADER_SCAN_LIMIT = 0x40000 };

static unsigned int read16(const unsigned char *p)
{
    return (unsigned int)p[0] | (unsigned int)p[1] << 8;
}

static unsigned int read32(const unsigned char *p)
{
    return read16(p) | read16(p + 2) << 16;
}

static unsigned int ifd_count(const unsigned char *tiff, unsigned int size,
                              unsigned int offset)
{
    unsigned int count;
    if (offset > size || size - offset < 2) return 0;
    count = read16(tiff + offset);
    return count <= (size - offset - 2) / 12 ? count : 0;
}

static unsigned char *find_metering_entry(unsigned char *file, unsigned int destination)
{
    unsigned int app1_length, tiff_size, ifd0, count, i, exif_ifd = 0;
    unsigned char *tiff;
    if (file[0] != 0xff || file[1] != 0xd8 || file[2] != 0xff || file[3] != 0xe1 ||
        file[6] != 'E' || file[7] != 'x' || file[8] != 'i' || file[9] != 'f' ||
        file[10] || file[11]) return 0;
    app1_length = (unsigned int)file[4] << 8 | file[5];
    if (app1_length < 8 || app1_length + 4 > destination - (unsigned int)file) return 0;
    tiff = file + 12;
    tiff_size = app1_length - 8;
    if (tiff_size < 8 || tiff[0] != 'I' || tiff[1] != 'I' || read16(tiff + 2) != 42)
        return 0;
    ifd0 = read32(tiff + 4);
    count = ifd_count(tiff, tiff_size, ifd0);
    for (i = 0; i < count; ++i) {
        unsigned char *entry = tiff + ifd0 + 2 + 12 * i;
        if (read16(entry) == 0x8769 && read16(entry + 2) == 4 && read32(entry + 4) == 1)
            exif_ifd = read32(entry + 8);
    }
    count = exif_ifd ? ifd_count(tiff, tiff_size, exif_ifd) : 0;
    for (i = 0; i < count; ++i) {
        unsigned char *entry = tiff + exif_ifd + 2 + 12 * i;
        if (read16(entry) == 0x9207 && read16(entry + 2) == 3 && read32(entry + 4) == 1)
            return entry;
    }
    return 0;
}

static unsigned char *find_jpeg_header(unsigned int destination)
{
    unsigned int address = destination & ~0xfffu;
    for (;;) {
        unsigned char *page = (unsigned char *)address;
        if (page[0] == 0xff && page[1] == 0xd8 && page[2] == 0xff && page[3] == 0xe1 &&
            page[6] == 'E' && page[7] == 'x' && page[8] == 'i' && page[9] == 'f' &&
            !page[10] && !page[11]) return page;
        if (address < 0x1000 || destination - address + 0x1000 > JPEG_HEADER_SCAN_LIMIT)
            return 0;
        address -= 0x1000;
    }
}

static int main_still(const struct FM_StillJpegDescriptor *input)
{
    return input->x == 0 && input->y == 0 && input->width >= 1000 && input->height >= 1000;
}

static void highlight_capture_metadata(struct FM_StillJpegCall *call)
{
    struct FM_StillJpegDescriptor *input = &call->input;
    unsigned char *file, *entry;
    if (!highlight_xpp_selected() || !main_still(input)) return;
    file = find_jpeg_header(input->destination);
    if (!file) return;
    entry = find_metering_entry(file, input->destination);
    /* Highlight retains Multi as its native carrier. Change only the confirmed
     * stock Multi tag; Spot/Average captures and unknown metadata pass through. */
    if (entry && read16(entry + 8) == 5) {
        entry[8] = FM_Exposure_requestedPhotometry() == FM_ADDED_PHOTOMETRY_RAW ? 254 : 255;
        entry[9] = 0;
    }
}

static void register_highlight_capture_metadata(void)
{
    (void)FM_StillJpeg_registerInput(highlight_capture_metadata, 200);
}
FM_ON(FM_BootSettings, register_highlight_capture_metadata);
