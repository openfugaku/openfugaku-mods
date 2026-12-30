/* Opt-in instrumentation for the retained GL display. All times are unsigned
 * 3 MHz readings. Keep job kinds and multiplicity even for excluded samples. */
#ifndef FM_GPU_CALIBRATION_H
#define FM_GPU_CALIBRATION_H
#ifdef FM_GPU_CALIBRATION
enum FM_GPU_Case {
    FM_GPU_MARKER, FM_GPU_PAN, FM_GPU_OVER,
    FM_GPU_FLAT_SMALL, FM_GPU_FLAT_HALF, FM_GPU_FLAT_FULL,
    FM_GPU_BLEND_SMALL, FM_GPU_BLEND_HALF, FM_GPU_BLEND_FULL,
    FM_GPU_TEX_SMALL, FM_GPU_TEX_HALF, FM_GPU_TEX_FULL,
    FM_GPU_LINEAR, FM_GPU_MAGNIFY, FM_GPU_TEX_BLEND, FM_GPU_DOUBLE,
    FM_GPU_BATCH_8, FM_GPU_CALLS_8, FM_GPU_BATCH_32, FM_GPU_CALLS_32,
    FM_GPU_COPY_8, FM_GPU_COPY_64, FM_GPU_COPY_240, FM_GPU_COPY_480,
    FM_GPU_UPLOAD_8, FM_GPU_UPLOAD_64, FM_GPU_CAPTURE_8, FM_GPU_CAPTURE_64,
    FM_GPU_CLEAR, FM_GPU_FINISH, FM_GPU_FLUSH,
    FM_GPU_CASES
};
struct FM_GPU_Sample {
    unsigned int kind, number, block, ordinal, target, export_rows;
    unsigned int draws, vertices, flat_pixels, texture_pixels, blended_pixels, update_bytes;
    unsigned int boundary, start, locked, bound, issued, exported, ready, shown, shown_boundary;
    unsigned int lists, copies, fills, list_start, list_irq, copy_start, copy_irq;
    unsigned int fill_start, fill_irq, list_irqs, copy_irqs, fill_irqs, words, fault;
    unsigned int boundary_time, marker, probe, expected_source, first_copy_start, first_copy_irq;
};

/* VGLIB, private context current. Create and destroy are outside timed
 * samples. Restore the original menu pixels before deleting the texture. */
int FM_GPU_writeGeometry(const void *source, unsigned int bytes);
int FM_GPU_capture(void);
int FM_GPU_paint(struct FM_GPU_Sample *sample);
int FM_GPU_restore(void);
void FM_GPU_release(void);
void FM_GPU_commands(unsigned int words);
void FM_GPU_launch(int index);
void FM_GPU_interrupt(unsigned int bits);
unsigned int FM_GPU_clock(void);
extern struct FM_GPU_Sample *volatile FM_GPU_active;
#endif
#endif
