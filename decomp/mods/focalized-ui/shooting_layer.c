#include "overlay.h"
#include "assets.h"
#include "StockDisplay.h"
#include "rec_display.h"
#include "focal_banners.h"
#include "shooting_layer.h"
#include "fm_focal_host_display.h"
#include "focal_ui.h"
#include "session_platform.h"

static unsigned int banner_host;

unsigned int Focalized_bannerHostID(void)
{
    return banner_host;
}

/* Focal keeps the display while any of these shows. */
int Focalized_shootingLayerShown(void)
{
    return FM_FocalDisplay_owner() != FM_FOCAL_DISPLAY_STOCK &&
        (Focal_BannersShown() || Focalized_stockDisplayShown() || Focalized_recDisplayShown() ||
         Focalized_overlayShown());
}

/* The REC display: an ordinary screen-sized component. */
void Focalized_ShootingLayer(void)
{
    FOCAL_COMPONENT(Focalized_ShootingLayer) {
        Clay_Dimensions size = Focal_screenSize();
        FOCAL_LAYER(FOCAL_ID("focalized-shooting-layer"),
            .layout = {.sizing = {CLAY_SIZING_FIXED(size.width),
                                  CLAY_SIZING_FIXED(size.height)}}) {
            Focalized_StockDisplay();
        }
    }
}

/* Banners, floating over whichever screen shows. A
 * banner with an action takes keys before the screen beneath it. */
void Focalized_BannerHost(void)
{
    FOCAL_COMPONENT(Focalized_BannerHost) {
        Clay_Dimensions size = Focal_screenSize();
        Clay_ElementId host = FOCAL_ID("focalized-banner-host");
        banner_host = host.id;
        if (!Focal_BannersShown()) {
            Focal_prioritizeLayer(0);
            return;
        }
        Focal_prioritizeLayer(host.id);
        FOCAL_LAYER(host,
            .layout = {.sizing = {CLAY_SIZING_FIXED(size.width),
                                  CLAY_SIZING_FIXED(size.height)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = FOCAL_BANNER_Z}) {
            Focal_Banners();
        }
    }
}
