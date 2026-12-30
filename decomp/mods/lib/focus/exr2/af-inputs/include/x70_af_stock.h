#ifndef X70_AF_STOCK_H
#define X70_AF_STOCK_H
/* Stock autofocus state as the providers beside this library read and write
 * it. Offsets/widths from the stock corpus
 * and app/control/af/profile/profile_policy.h and s5_4_contrast_scan.h.
 * No guessed motor fields are exposed here.
 */
/* PafCorrelationWork / PafLineQuality: paf_algorithm.h; 0134a20c
 * writes lines at +83c, flags +84, phase +8c and signed defocus +90.
 * PafTask 013480a0 places A/B at slot +2300/+2f00 with 24-byte headers;
 * s54_run_s1_pdaf_request 0124aa04 uses work prefix 60 and bank 37510.
 * These unions preserve complete stock strides without exposing guesses.
 */
union af_stock_pd_line {
    unsigned char bytes[0x94];
    struct { unsigned char prefix[0x84]; unsigned int flags, response_ratio;
             int shift_8_8, defocus_16_16; };
};
union af_stock_pd_work {
    unsigned char bytes[0xb6c];
    struct { unsigned char prefix_820[0x820]; int curve_samples; };
    struct { unsigned char prefix_83c[0x83c]; union af_stock_pd_line lines[4]; };
};
union af_stock_pd_group {
    unsigned char bytes[0xc00];
    struct { unsigned char header[0x24]; union af_stock_pd_work work; };
};
struct af_stock_pd_slot {
    unsigned char prefix[0x2300]; union af_stock_pd_group groups[2];
};
struct af_stock_pd_bank {
    unsigned char header[0x10]; struct af_stock_pd_slot areas[15];
};
struct af_stock_pd_buffers {
    unsigned char prefix[0x60]; struct af_stock_pd_bank banks[3];
};
typedef char af_pd_line_size_check[sizeof(union af_stock_pd_line)==0x94?1:-1];
typedef char af_pd_bank_size_check[sizeof(struct af_stock_pd_bank)==0x37510?1:-1];
struct af_stock_hybrid { union {
    /* 0162db68/70, s5_4_profile_policy.h, decision 0124acf4. */
    struct { unsigned char pad_9c[0x9c]; int pdaf_area_class; };
    /* The lens-coordinate mode the candidate target at +2280 is in: decision
     * 0124acf4 converts it with the mode at +a0. */
    struct { unsigned char pad_a0[0xa0]; int lens_coordinate_mode; };
    struct { unsigned char pad_a4[0xa4]; struct af_stock_pd_buffers *paf_work; };
    struct { unsigned char pad_d0[0xd0]; short upper_focus_limit_pulses, lower_focus_limit_pulses; };
    struct { unsigned char pad_d8[0xd8]; short drive_target_pulses; };
    struct { unsigned char pad_dc[0xdc]; int drive_approach_direction; };
    struct { unsigned char pad_e0[0xe0]; unsigned char pdaf_sample_count; };
    struct { unsigned char pad_528[0x528]; int hybrid_outcome; };
    struct { unsigned char pad_666[0x666]; short measurement_command_target_pulses; };
    struct { unsigned char pad_668[0x668]; int measurement_command_direction; };
    struct { unsigned char pad_227c[0x227c]; unsigned int pdaf_result_quality; };
    /* The candidate target s54_capture_s1_pdaf_result (01249a3c) writes; for
     * area classes 0/6 it is in frame 1 (0124acf4). */
    struct { unsigned char pad_2280[0x2280]; short pdaf_returned_target_pulses; };
    struct { unsigned char pad_2282[0x2282]; unsigned char processed_area_count; };
}; };
extern struct af_stock_hybrid s54_s1_hybrid_state;
/* Only the prefix edited by AF is qualified across the supported bodies.
 * The native plan tail is larger on XE2/XE2S and remains deliberately opaque. */
struct s54_contrast_scan_plan_prefix {
    unsigned char reserved_0[8];
    unsigned int status;
    unsigned int scan_direction;
    short start_pulses, end_pulses;
};
typedef char s54_contrast_scan_plan_prefix_size_check[
    sizeof(struct s54_contrast_scan_plan_prefix) == 0x14 ? 1 : -1];
extern struct s54_contrast_scan_plan_prefix s54_contrast_scan_plan_work;
/* Stock S1 target-drive state, 017975d0; s5_4_timing.h. Position is signed
 * pulse bits paired with the stock approach frame (0..2), not +/- direction. */
struct af_stock_timing { unsigned short position, padding; int zoom, aperture, frame; };
struct af_stock_focus_drive {
    int item, iris_target;
    struct af_stock_timing target;
    int focus_complete, iris_complete, stage_complete;
    short target_correction, direction_correction;
};
extern struct af_stock_focus_drive s54_s1_focus_drive;
#endif
