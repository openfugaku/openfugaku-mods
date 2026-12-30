/* The menu's own marks on X-Processor 5 bodies, from the project's icons
 * (lib/icons, drawn from its own SVG sources): the mark of a row that opens
 * a page or a list, the back mark and the rail's tabs.
 * Nothing here is stock artwork; every role of a stock picture stays
 * absent (absent.c). The pictures provider's artwork
 * (focal_runtime_pictures_icons.h) rasterizes the icons a layout draws. */
#include "assets.h"
#include "focal_components.h"
#include "x70_icons.h"

int Focalized_x70AssetResolve(enum Focal_AssetRole role, struct Focal_ResolvedAsset *asset)
{
    struct Focal_ResolvedAsset found = {0};
    switch (role) {
    case FOCAL_ASSET_CHEVRON:
    case FOCAL_ASSET_BACK:
        /* One path: the components turn it for the back mark. */
        found.id = X70_ICON_DISCLOSURE;
        found.kind = FOCAL_ASSET_KIND_VECTOR;
        break;
    /* The rail's tabs (menu_root.c gives each page of the root the role of
     * what stock's catalog says it is): the project's own icon of each of
     * stock's tabs (lib/icons, drawn beside stock's rail, nothing copied),
     * with no number, as stock tells its tabs apart by their icons. */
    case FOCAL_ASSET_TAB_IMAGE_QUALITY:
    case FOCAL_ASSET_TAB_AF_MF:
    case FOCAL_ASSET_TAB_SHOOTING:
    case FOCAL_ASSET_TAB_FLASH:
    case FOCAL_ASSET_TAB_MOVIE:
    case FOCAL_ASSET_TAB_AUDIO:
    case FOCAL_ASSET_TAB_TIME_CODE:
    case FOCAL_ASSET_TAB_SETUP:
    case FOCAL_ASSET_TAB_NETWORK:
    case FOCAL_ASSET_TAB_MY_MENU:
    case FOCAL_ASSET_TAB_PLAYBACK:
        found.id = x70_icons_stock_tab(1u + (unsigned int)(role - FOCAL_ASSET_TAB_IMAGE_QUALITY));
        found.kind = FOCAL_ASSET_KIND_TAB_ICON;
        break;
    default:
        return 0;
    }
    if (asset) *asset = found;
    return 1;
}

/* No page of the tree carries artwork of its own on this generation: a tab's
 * role comes from Focalized_pageTabs (menu_root.c). */
enum Focal_AssetRole Focalized_x70TabRole(unsigned int artwork)
{
    (void)artwork;
    return FOCAL_ASSET_NONE;
}
