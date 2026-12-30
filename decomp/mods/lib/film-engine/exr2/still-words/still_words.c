/* Still words of the X100VI 1.31 in the builders this body shares with it:
 * the 9x9 luma filter selection for every X100VI film,
 * the detail stage of its color films, and for ACROS the demosaic thresholds and restoration bytes and the detail
 * rings. The X100VI indexes them by ISO step, this body by ISO class: step = class + 1 (ISO 100 is step 1 and
 * class 0, whole stops). Its ACROS NR row and detail gains have no counterpart in this body's units; the gains
 * here and in develop.c are measured. The chroma NR bytes and channel record stay the body's noise tuning. Other
 * films keep the body's words. */
#include <stdint.h>
#include "fm_event.h"
#include "fm_still_passes.h"
#include "x70mod.h"
#include "../include/fm_film_exr2.h"
#include "connectivity/ptp/vendor/imaging_config/scan_option_layout.h"
#include "connectivity/ptp/vendor/imaging_config/scan_ten_bit_coefficients.h"
#include "connectivity/ptp/vendor/imaging_config/scan_parameter_record.h"
#include "connectivity/ptp/vendor/imaging_config/scan_initial_nine_bit.h"
#include "connectivity/ptp/vendor/imaging_config/scan_byte_gain.h"
#include "connectivity/ptp/vendor/imaging_config/scan_export_parameters.h"

void scan_serialize_configuration(void);
void scan_compute_ten_bit_coefficients(const struct scan_options *, struct scan_ten_bit_coefficients *);
void scan_compute_parameter_record(const struct scan_options *, struct scan_parameter_record *);
void scan_compute_export_parameters(const struct scan_options *, struct scan_export_parameters *);

enum { CLASSES = 10, OFF = 0 };

/* An X100VI film's look at an ISO class the X100VI words cover. */
static int x100vi_film(const struct scan_options *o, FM_FilmLook *look)
{
    unsigned int marker = (unsigned int)o->option_114;
    FM_FilmId film;
    return (unsigned int)o->option_0f4 < CLASSES &&
           FM_FilmExr2_lookOf(marker, &film, look) == FM_FILM_ADDED && film == marker && look->ported;
}

/* 9x9 luma filter (FFF44504..20): selector 0x3661df8 at steps 1..10, color films then ACROS; profiles 4 and 5
 * of 0x3661c90, the fifteen octant coefficients sign-extended. OFF is the builder's own identity. */
const unsigned char film_still_luma_profile[2][CLASSES] = {
    {OFF, OFF, OFF, 5, 5, 5, 5, 5, 4, 4},
    {5, 5, 5, 5, 5, 5, 5, 5, 4, 4},
};
const short film_still_luma_kernel[2][15] = {
    {488, 161, 53, -76, -23, 11, 13, 4, 0, 0, 8, 2, 0, 0, 0},
    {664, 148, 33, -103, -23, 16, 55, 12, -9, 5, -19, -4, 3, -2, 1},
};

void film_still_luma_filter(const struct scan_options *o, struct scan_ten_bit_coefficients *out)
{
    FM_FilmLook look;
    unsigned int i, profile;
    scan_compute_ten_bit_coefficients(o, out);
    if (!x100vi_film(o, &look))
        return;
    profile = film_still_luma_profile[look.monochrome_detail][o->option_0f4];
    if (profile == OFF) {
        out->enabled = 0;
        out->coefficients[0] = 0x3ff;
        for (i = 1; i != 15; ++i) out->coefficients[i] = 0;
        return;
    }
    for (i = 0; i != 15; ++i) out->coefficients[i] = (unsigned short)film_still_luma_kernel[profile - 4][i];
}

/* ACROS demosaic: the two switch thresholds (FFF44228, before the grid scale) from 0x3668e38 at steps 1..10, and
 * the three restoration bytes (FFF4422c) 31 where color films hold 16, 16, 8 (0x3668988). */
const unsigned short film_acros_thresholds[CLASSES][2] = {
    {200, 100}, {200, 100}, {200, 100}, {200, 100}, {400, 100},
    {400, 100}, {800, 200}, {800, 400}, {800, 400}, {1600, 800},
};

void film_acros_demosaic(const struct scan_options *o, struct scan_export_parameters *out)
{
    FM_FilmLook look;
    scan_compute_export_parameters(o, out);
    if (!x100vi_film(o, &look) || !look.monochrome_detail)
        return;
    out->words[1] = film_acros_thresholds[o->option_0f4][0];
    out->words[2] = film_acros_thresholds[o->option_0f4][1];
    out->tail[0] = out->tail[1] = out->tail[2] = 31;
}

/* Detail stage (FFF44700..54), the record the stock builders have filled by this last call. ACROS: the
 * X100VI's class-2 ring selection, rows 4 and 5 of 0x3658890, row 5 from step 5; range 64 and 32. */
const unsigned char film_acros_rings[2][10] = {
    {31, 4, 4, 0, 0, 0, 0, 0, 0, 0},
    {31, 8, 8, 4, 4, 4, 2, 2, 2, 2},
};

/* Color films, the same words for every one: kernel rows of the group at +0x828 (the second from step 8),
 * curve entry 0 of 0x36575e0 (knees, then slope and offset of three segments), rings, and the upper range by
 * step. */
const short film_color_detail_kernel[2][10] = {
    {256, 55, -43, -21, -29, 0, 3, 0, 0, 0},
    {256, 88, 0, -52, -46, -8, 0, 0, 0, 0},
};
const unsigned char film_color_detail_curve[8] = {127, 164, 128, 0, 0, 127, 0, 127};
const unsigned char film_color_detail_rings[10] = {31, 5, 4, 4, 3, 2, 0, 0, 0, 0};
const unsigned char film_color_detail_upper[CLASSES] = {56, 56, 56, 56, 56, 48, 48, 32, 24, 24};

/* Gain: the X100VI's product in this body's operator units is measured, 41 at SHARPNESS 0 and base ISO
 * (measured); its SHARPNESS factor (16 a step, 64 at 0; option_118 = 2 - SHARPNESS)
 * and ISO factor (of 40, by step) are the firmware's. */
enum { COLOR_DETAIL_GAIN = 41 };
const unsigned char film_color_detail_sharpness[5] = {96, 80, 64, 48, 32};
const unsigned char film_color_detail_iso[CLASSES] = {40, 40, 40, 40, 30, 10, 10, 10, 10, 10};

void film_still_detail(const struct scan_options *o, struct scan_parameter_record *out)
{
    FM_FilmLook look;
    unsigned int i, iso_class;
    scan_compute_parameter_record(o, out);
    if (!x100vi_film(o, &look))
        return;
    iso_class = (unsigned int)o->option_0f4;
    out->lower = 64;
    if (look.monochrome_detail) {
        for (i = 0; i != 10; ++i) out->parameters[i] = film_acros_rings[iso_class >= 4][i];
        out->upper = 32;
        return;
    }
    if ((unsigned int)o->option_118 >= 5)
        return;
    for (i = 0; i != 10; ++i) {
        ((struct scan_initial_nine_bit_coefficients *)out)->coefficients[i] =
            (unsigned short)film_color_detail_kernel[iso_class >= 7][i];
        out->parameters[i] = film_color_detail_rings[i];
    }
    for (i = 0; i != 8; ++i) ((struct scan_initial_parameter_record *)out)->parameters[i] = film_color_detail_curve[i];
    ((struct scan_byte_gain_output *)out)->gain = (unsigned char)(
        (COLOR_DETAIL_GAIN*film_color_detail_sharpness[o->option_118]*film_color_detail_iso[iso_class] + 1280u)/2560u);
    out->upper = film_color_detail_upper[iso_class];
}

FM_HOOK_CALL(scan_serialize_configuration, scan_compute_ten_bit_coefficients, 1, film_still_luma_filter);
FM_HOOK_CALL(scan_serialize_configuration, scan_compute_export_parameters, 1, film_acros_demosaic);
FM_HOOK_CALL(scan_serialize_configuration, scan_compute_parameter_record, 1, film_still_detail);
