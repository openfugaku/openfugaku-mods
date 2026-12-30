#include "x70mod.h"
#include "fm_raw_conversion.h"
#include "api.h"
#include "target/fm_picture_metadata_port.h"
FM_EVENT_DEFINE(FM_RawConversionInvalidated);
#if FM_PICTURE_METADATA_NATIVE
#include "fm_camera_state.h"
#include "fm_picture_metadata.h"
#include "target/fm_picture_metadata_provider.h"
#include "ui/playback/playback_request_packets.h"
static FM_PictureSource source;

static void source_invalidated(uint32_t revision)
{
    const struct FM_RawConversionInvalidated event = {revision};
    FM_RawConversionInvalidated_emit(&event);
}

static void connect_source_invalidation(void)
{
    FM_PictureMetadata_onSourceInvalidated(source_invalidated);
}
FM_ON(FM_BootSettings, connect_source_invalidation);

extern int playback_service_send_0116(const unsigned int *packet);

static int select_raw_source(const struct playback_raw_conversion_request *packet)
{
    FM_PictureMetadata_expectSelection(packet->token);
    int status = playback_service_send_0116((const unsigned int *)packet);
    if (status)
        FM_PictureMetadata_refuseSelection(packet->token);
    return status;
}
FM_HOOK_CALL(playback_raw_convert_select, playback_service_send_0116, 1, select_raw_source);

static void playback_mode_changed(void)
{
    /* A selection begins in PLAY, where the stock mode event denotes a
     * mode change rather than a transition between REC idle states. */
    FM_PictureMetadata_invalidateSource();
}
FM_ON(FM_CameraStateChanged, playback_mode_changed);
#endif

FM_EVENT_DEFINE(FM_RawConversionOpened);

static X70_SHARED unsigned int opened;

/* ui_initialize_raw_conversion_settings reads the list cursor after setting
 * stock's rows from the RAF. */
int ui_menu_get_cursor_field_1368(void);
int fm_raw_conversion_open(void)
{
    struct FM_RawConversionOpened event = {.count = ++opened};
#if FM_PICTURE_METADATA_NATIVE
    FM_PictureMetadata_selected(&source);
    event.source = &source;
#endif
    FM_RawConversionOpened_emit(&event);
    return ui_menu_get_cursor_field_1368();
}
FM_HOOK_CALL(ui_initialize_raw_conversion_settings, ui_menu_get_cursor_field_1368, 1, fm_raw_conversion_open);
