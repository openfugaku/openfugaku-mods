#ifndef FM_ULTRAFINE_H
#define FM_ULTRAFINE_H

#include <stdbool.h>

/* FM_ULTRAFINE_SWITCH: 1 where the encoder asks for each FINE still
 * (fm_still_jpeg.h) instead of taking a quality of its own. */
#ifndef __has_include
#define __has_include(header) 0
#endif
#if __has_include(<target/fm_still_jpeg_switch.h>)
#include <target/fm_still_jpeg_switch.h>
#else
#define FM_ULTRAFINE_SWITCH 0
#endif

/* Add ULTRAFINE and ULTRAFINE+RAW to IMAGE QUALITY, with their mark on the
 * shooting and playback displays and in the pictures' MakerNote, from
 * FM_BootSettings and whenever that changes. */
void FM_Ultrafine_offer(bool offered);

#endif
