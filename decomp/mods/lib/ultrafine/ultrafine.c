#include "fm_ultrafine.h"
#include "fm_still_jpeg_ultrafine.h"
#include "fm_picture_ultrafine.h"
#include "fm_stock_display_ultrafine.h"

#if !FM_ULTRAFINE_SWITCH
void FM_Ultrafine_offer(bool offered)
{
    FM_StillJpeg_offerUltrafine(offered);
    FM_PictureMetadata_tagUltrafine(FM_StillJpeg_ultrafineSelected);
    FM_StockDisplay_markUltrafine(FM_StillJpeg_ultrafineSelected, FM_PictureMetadata_ultrafineShown);
}
#endif
