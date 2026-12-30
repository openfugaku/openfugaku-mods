/* The AF gate at S1: the brightness at the AF area (from exposure) and the PD
 * gate threshold it is compared with, through the stock S1 query ABI. af's
 * S1 latch and its session probe both read it here. */
#include "api.h"
#include "x70_af_inputs.h"
#include "fm_exposure_af_area.h"
int configuration_read_i8(unsigned int);
extern struct { int item; } request __asm__("s54_s1_hybrid_state");
extern int resource_id(void) __asm__("s54_read_selection_list_unknown_1e0c");
extern int area(int) __asm__("s54_get_item_selection_mode");
extern void geometry(int, int *, int *, unsigned short *, int *) __asm__("s54u_query_selection_window_parameters");
extern int select_size(int, int, int, unsigned short *, int *, unsigned int *) __asm__("select_work_scale");
extern unsigned int snapshot(int) __asm__("s54_query_channel_snapshot");
extern void bounds(int, unsigned int, int, int, int, unsigned int *, unsigned int *) __asm__("peak_gate_select_index_bounds");
extern int aperture_bin(int, unsigned int) __asm__("operation_find_ratio_threshold");
/* Stock 01350500's signed-byte, truncation-toward-zero and s16 stages. */
int x70_af_meter_threshold(unsigned int gate_key, int area_class, unsigned int bucket, int item,
                           int (*read_gate)(unsigned int))
{
    static const unsigned int keys[] = {0xe16c,0xe16f,0xe16d,0xe16e,0xe170,0xe171};
    int threshold = (short)(100 * read_gate(gate_key) / 8);
    unsigned int mapped = x70_af_meter_bucket(item, bucket);
    if (mapped != 2) {
        if (mapped > 2) --mapped;
        threshold = (short)(threshold + 100 * configuration_read_i8(0xe166 + mapped) / 4);
    }
    if ((unsigned int)(area_class - 1) < 6)
        threshold = (short)(threshold + 100 * configuration_read_i8(keys[area_class - 1]) / 4);
    return threshold;
}
void x70_af_meter_read(struct x70_af_meter *m, int (*read_gate)(unsigned int))
{
    int geom[2], record[2];
    unsigned short size;
    unsigned int first, second, bucket;
    m->item = request.item; m->resource = resource_id(); m->area_class = area(m->item);
    m->brightness = FM_Exposure_afAreaBrightness();
    geometry(m->item, &m->mode, geom, &size, record);
    select_size(m->mode, m->resource, m->area_class, &size, geom, &bucket);
    bounds(m->resource, snapshot(m->resource), m->area_class, 0, m->mode, &first, &second);
    m->aperture_bin = aperture_bin(m->resource, first);
    m->gate_key = X70_AF_GATE_FIRST + m->aperture_bin;
    m->factory_gate = configuration_read_i8(m->gate_key);
    m->threshold = x70_af_meter_threshold(m->gate_key, m->area_class, bucket, m->item, read_gate);
    m->margin = m->brightness - m->threshold;
    m->baseline = first; m->bucket = bucket;
}
