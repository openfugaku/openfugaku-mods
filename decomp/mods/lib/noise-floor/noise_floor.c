#include "fm_development_noise_floor.h"
#include "fm_noise_floor.h"

#if !FM_NOISE_FLOOR_GAIN
void FM_NoiseFloor_offer(bool offered) { FM_Development_offerNoiseFloor(offered); }
#endif
