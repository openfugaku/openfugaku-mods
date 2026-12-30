/* The resident SD card loader (../../../xe5_card_loader) built for an SD boot
 * v2 card: the same adapter with the staged path in front of the SD card
 * path. One source, so the two builds cannot drift. The headers are named
 * here as well because the build takes a mod's libraries from its own files. */
#define FM_XE5_CARD_LOADER_STAGED 1
#include "fm_xp5_load_window.h"
#include "fm_late_hooks.h"
#include "fm_xe5_card_bundle.h"
#include "fm_xe5_staged_bundle.h"
#include "fm_xp5_staged_place.h"
#include "x70mod.h"
#include "../../../xe5_card_loader/arch/aarch64/loader.c"
