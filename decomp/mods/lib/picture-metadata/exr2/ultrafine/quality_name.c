/* ULTRAFINE as the MakerNote's quality name, written with a still and read
 * back when playback decodes one. */
#include "fm_event.h"
#include "api.h"
#include "x70mod.h"
#include "x70_makernote.h"
#include "media/exif.h"
#include "media/metadata.h"
#include "media/tiff_parse_state.h"
#include "media/image_work.h"
#include "playback/browser/exif_metadata.h"
#include "../../include/fm_picture_ultrafine.h"

X70_SHARED unsigned int jpeg_ultra_fine_playback;
/* Read by stock's capture task, on either core. */
X70_SHARED static bool (*volatile taken)(void);

void FM_PictureMetadata_tagUltrafine(bool (*taking)(void)) { taken = taking; }
bool FM_PictureMetadata_ultrafineShown(void) { return jpeg_ultra_fine_playback != 0; }

static const char quality_name[8] = "ULTRA  ";

void jpeg_stamp_metadata(struct stage_state *state, const void *primary)
{
    record_store_debug_slant_metadata(state, primary);
    /* This verified call receives image->metadata_42c after every stock
     * metadata constructor and saved-profile copy have completed. */
    struct image_work *image = (struct image_work *)((unsigned char *)primary -
        __builtin_offsetof(struct image_work, metadata_42c));
    bool (*taking)(void) = taken;
    if (taking && taking())
        app_copy_bytes(((struct metadata_block *)image->metadata_91c)->description_34,
                       quality_name, sizeof quality_name);
}
FM_HOOK_CALL(record_prepare_capture_output, record_store_debug_slant_metadata, 1, jpeg_stamp_metadata);

static unsigned int read16(const unsigned char *p, int big)
{ return big ? ((unsigned int)p[0] << 8) | p[1] : p[0] | ((unsigned int)p[1] << 8); }
static unsigned int read32(const unsigned char *p, int big)
{ return big ? (read16(p,big) << 16) | read16(p+2,big) : read16(p,big) | (read16(p+2,big) << 16); }

/* Stock validated the directory and payload first (lib/makernote); preserve
 * every stock quality and reject malformed input. */
static void jpeg_parse_quality(unsigned char *input, unsigned char *tiff, struct exif_parser *parser, int result)
{
    const struct exif_state *state = parser->state;
    int big = state->motorola_5c != 0;
    unsigned int count = read16(input, big), i;
    if (count > ((unsigned int)result - 2) / 12) return;
    for (i=0; i<count; ++i) {
        const unsigned char *entry = input + 2 + i*12;
        if (read16(entry,big) == 0x1000 && read16(entry+2,big) == 2 && read32(entry+4,big) == 8) {
            unsigned int offset = read32(entry+8,big);
            const unsigned char *text = tiff + offset;
            if ((unsigned int)text < (unsigned int)tiff ||
                (unsigned int)text - (unsigned int)state->base_54 > state->size_34 ||
                state->size_34 - ((unsigned int)text - (unsigned int)state->base_54) < 8) return;
            unsigned int n;
            for (n=0; n<8 && text[n] == (unsigned char)quality_name[n]; ++n) {}
            if (n==8) ((struct tiff_parse_state *)parser->state)->value_071_1 = 6;
            break;
        }
    }
}
X70_SHARED static struct x70_makernote_reader quality_reader = {0, jpeg_parse_quality};
static void register_quality_reader(void) { (void)x70_makernote_read(&quality_reader); }
FM_ON(FM_BootSettings, register_quality_reader);

void jpeg_decode_metadata(void *destination, void *source)
{
    const struct exif_file *file = source;
    unsigned int ultra = file->unknown_18 == 6;
    playback_decode_exif_metadata(destination, source);
    /* Stock's quality classification maps FINE (2) to display class 1.
     * The added MakerNote identity has the same JPEG format and geometry. */
    if (ultra) ((union PlaybackDecodedMetadata *)destination)->record.value_8c = 1;
    jpeg_ultra_fine_playback = ultra;
}
FM_HOOK_CALL(playback_still_prepare_image_metadata, playback_decode_exif_metadata, 1, jpeg_decode_metadata);
FM_HOOK_CALL(playback_still_prepare_thumbnail_metadata, playback_decode_exif_metadata, 1, jpeg_decode_metadata);
FM_HOOK_CALL(playback_image_decode_source, playback_decode_exif_metadata, 1, jpeg_decode_metadata);
