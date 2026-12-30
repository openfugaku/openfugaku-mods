#include "fm_hyperfocal_x70.h"

#ifndef READ
#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#endif

/* overlay_append_aperture_label formats ov48u_record_state->scaled_value
 * (app/ui/menus/overlay_time_status.h); with the aperture ring at A it is the
 * aperture the exposure program has chosen. */
struct hyperfocal_display_state {
    unsigned char reserved_000[0x136];
    unsigned short f_number;
};
extern struct hyperfocal_display_state *ov48u_record_state;
#define F_WIDEST 280
#define F_NARROWEST 1600

unsigned int FM_hyperfocalFNumber(void)
{
    struct hyperfocal_display_state *display = READ(ov48u_record_state);
    unsigned int value = display ? READ(display->f_number) : 0;

    if (value < F_WIDEST)
        return F_WIDEST;
    return value > F_NARROWEST ? F_NARROWEST : value;
}

int FM_hyperfocalPulses(unsigned int coc_um)
{
    unsigned int steps = FM_HYPERFOCAL_PULSES_PER_MM * coc_um * FM_hyperfocalFNumber() / 100000;
    return FM_HYPERFOCAL_INFINITY_PULSES + (int)steps;
}
