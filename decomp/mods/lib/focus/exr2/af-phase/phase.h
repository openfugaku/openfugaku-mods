#ifndef X70_AF_PHASE_H
#define X70_AF_PHASE_H
/* Minimal ARM ABI views; the complete matching-tree layouts are in
 * s5-4-hi-u/paf_algorithm.h and operation_engine_buffers.h. */
struct af_pd_extraction {
    unsigned int input[8];
    unsigned short option, padding;
    short *samples[2];
    unsigned int *curve, *totals, *saturation;
    int x, y, dimensions[2];
    unsigned int weights[4];
    int patterns[2], radius;
    unsigned short threshold, reserved;
    int category, scale[4];
};
struct af_pd_correlation {
    void *area;
    unsigned int *completion;
    unsigned short position, padding;
    unsigned char *group;
};
struct af_pd_combine {
    void *area;
    int mode;
    unsigned char *group[2], *work, *selection;
};
struct af_pd_task_request {
    void (*complete)(void *);
    const unsigned int *parameters;
    const unsigned char *areas;
    unsigned char *buffers;
};
/* Verified symbol bindings; private-area types are not exported by api.h. */
extern struct af_pd_task_request af_pd_request __asm__("paf_task_request");

#define PD_GROUP_BYTES 0xb90
#define PD_LINE_METRICS 0x860
#define PD_LINE_STRIDE 0x94
/* Offsets in a group's work (0x24 past the group). */
#define PD_WORK 0x24
#define PD_WORK_VALID_LINES 0xa94
#define PD_WORK_FLAGS 0xb20
#define PD_WORK_STATE 0xb30
#define PD_WORK_DEFOCUS 0xb34

struct FM_FocusPhaseGroup;
/* A group's result from its stock work. */
void FM_FocusExr2_groupResult(const unsigned char *group, struct FM_FocusPhaseGroup *result);

/* kept.c: the measurement being started and the group being read. */
void FM_FocusExr2_keepBegin(void *buffers);
void FM_FocusExr2_keepReading(const struct af_pd_correlation *request);
#endif
