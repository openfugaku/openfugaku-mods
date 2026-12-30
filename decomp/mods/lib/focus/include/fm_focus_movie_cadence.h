/* Focus interface for Movie AF-C cadence arrival-skip (Fix A) and standby smooth glide. */
#ifndef FM_FOCUS_MOVIE_CADENCE_H
#define FM_FOCUS_MOVIE_CADENCE_H

#include <stdint.h>

/* Install Movie AF-C cadence/standby-glide hooks.
 * When `services != NULL` (SD card or Wi-Fi debug start), enables FM_AFMOVIE_PRESET_DEFAULT.
 * When `services == NULL` (USB or test harness start), starts with flags == 0 (stock passthrough). */
int FM_FocusMovieCadence_start(uint32_t ticks, const void *services);
int FM_FocusMovieCadence_event(uint32_t id, uint32_t param, uint32_t ticks);
int FM_FocusMovieCadence_idle(uint32_t ticks);

#endif /* FM_FOCUS_MOVIE_CADENCE_H */
