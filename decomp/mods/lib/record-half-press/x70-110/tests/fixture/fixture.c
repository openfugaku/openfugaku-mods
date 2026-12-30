#include "x70mod.h"
#include "x70_record_half_press.h"
#include "x70_menu.h"
#include "x70_lifetime.h"
X70_SHARED struct x70_record_half_press_event half_fixture_events[16];
X70_SHARED unsigned int half_fixture_count, half_fixture_other, half_fixture_prior[4];
static void record(const struct x70_record_half_press_event *event)
{
    if (half_fixture_count < 16) half_fixture_events[half_fixture_count++] = *event;
}
static void second(const struct x70_record_half_press_event *event) { (void)event; half_fixture_other++; }
static void third(const struct x70_record_half_press_event *event) { (void)event; half_fixture_other++; }
static void fourth(const struct x70_record_half_press_event *event) { (void)event; half_fixture_other++; }
static void fifth(const struct x70_record_half_press_event *event) { (void)event; half_fixture_other++; }
__attribute__((section(".text.x70mod_runtime")))
int half_fixture_register(unsigned int index)
{
    const x70_record_half_press_observer callbacks[5] = {record, second, third, fourth, fifth};
    return x70_record_half_press_observe(index < 5 ? callbacks[index] : 0);
}
__attribute__((section(".text.x70mod_runtime")))
void half_fixture_previous(unsigned int code, unsigned int token, unsigned int phase)
{
    half_fixture_prior[0]++; half_fixture_prior[1]=code;
    half_fixture_prior[2]=token; half_fixture_prior[3]=phase;
}
__attribute__((section(".text.x70mod_runtime")))
void half_fixture_set_previous(void) { x70_menu_input_observer = half_fixture_previous; }
__attribute__((section(".text.x70mod_runtime")))
int half_fixture_ready(void) { return x70_record_half_press_ready(); }
__attribute__((section(".text.x70mod_runtime")))
unsigned int half_fixture_live(void) { return x70_lifetime_live(); }
__attribute__((section(".text.x70mod_runtime")))
unsigned int half_fixture_teardown(unsigned int hooks_stock) { return x70_lifetime_teardown(hooks_stock); }
