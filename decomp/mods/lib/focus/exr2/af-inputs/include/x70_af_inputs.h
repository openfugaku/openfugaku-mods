#ifndef X70_AF_INPUTS_H
#define X70_AF_INPUTS_H
enum {
#define AF_VALUE(name, value) X70_AF_##name = value,
#include "x70_af_gate.def"
#undef AF_VALUE
};
/* Only the scene acquisition owns this flag. Zero passes the signed read
 * unchanged, or a feature's answer to FM_FocusAfGateAsked. */
extern volatile unsigned int x70_af_force_pd;
int x70_af_gate_read(unsigned int key);
/* The same read without the forced value. */
int x70_af_gate_policy(unsigned int key);
void x70_af_decide(void);
struct x70_af_meter {
    int brightness, threshold, margin, gate_key, factory_gate;
    int aperture_bin, baseline, resource, bucket, area_class, item, mode;
};
void x70_af_meter_read(struct x70_af_meter *meter, int (*read_gate)(unsigned int));
/* The PD gate threshold alone, for a gate key (the first plus the aperture
 * bin), area class, size bucket and item; read_gate reads the gate key. */
int x70_af_meter_threshold(unsigned int gate_key, int area_class, unsigned int bucket, int item,
                           int (*read_gate)(unsigned int));
unsigned int x70_af_meter_bucket(int item, unsigned int bucket);
extern void (*x70_af_decision_observer)(void);
extern volatile unsigned int x70_af_start_sequence;
/* Reuse the prepared stock S1 acquisition geometry at the current pose.
 * Persistent private packet/output storage belongs to the caller through
 * completion, including after capture_send_event_3f27 cancellation. */
int x70_af_raw_at_rest(unsigned int packet[20], unsigned int output[20],
                       void (*started)(int), void (*done)(int));
#endif
