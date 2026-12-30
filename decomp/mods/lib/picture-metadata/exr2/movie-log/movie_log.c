/* Adds ExifTool's FujiFilm VideoRecordingMode to the MakerNote stock writes
 * for a movie. Stock keeps the note's size in the ExifIFD entry its writer
 * registered (exif_writer_state + 0x14); that count follows the note. */
#include "../../include/fm_movie_metadata.h"
#include "fm_hook.h"
#include "fm_maker_note.h"
#include "api.h"
#include "x70mod.h"
#include "media/exif.h"
#include "ui/record/ui_input_settings.h"

enum { VIDEO_RECORDING_MODE = 0x3803, F_LOG = 0x10, MOVIE_MODE = 0x2c };

FM_EVENT_DEFINE(FM_MovieRecordingQuery);

extern struct shared_ui_input_settings ui_input_settings;
extern struct exif_writer exif_writer_state;
int exif_write_makernote(struct exif_source *source, unsigned char *destination);

int FM_PictureMetadata_writeMovieNote(struct exif_source *source, unsigned char *destination)
{
    int size = exif_write_makernote(source, destination);
    unsigned int updated;
    bool f_log = false;
    if (size < 0 || ui_input_settings.record_mode != MOVIE_MODE) return size;
    FM_MovieRecordingQuery_emit(&(struct FM_MovieRecordingQuery){&f_log});
    if (!f_log) return size;
    updated = FM_MakerNote_setLong(destination, (unsigned int)size, VIDEO_RECORDING_MODE, F_LOG);
    if (updated != (unsigned int)size && exif_writer_state.unknown_14 != 0) {
        unsigned int *size_slot = (unsigned int *)exif_writer_state.unknown_14;
        if (*size_slot == (unsigned int)size) *size_slot = updated;
    }
    return (int)updated;
}
FM_HOOK_CALL(codec_process_exif, exif_write_makernote, 1, FM_PictureMetadata_writeMovieNote);
