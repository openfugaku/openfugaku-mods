/* EXR II boot-flight snapshot provider (X70 1.10). Fills the recorder's
 * snapshot body from the X70 state regions, scheduler words and TCB
 * tables (kernel context.h/scheduler.h/wait.h maps, as in the recorder
 * before this provider existed), and installs the boot checkpoints
 * around stock storage/record/configuration/subsystem initialization by
 * calling the recorder's checkpoint entry points. */
#include "x70mod.h"
#include "../include/fm_flight_snapshot.h"

int storage_initialize_controller(void);
int record_open_service(int);
void initialize_cfgdata_ram(void);
void cpu_driver_initialize_services(void);
void cpu_driver_initialize_subsystems(void);

static unsigned int word(unsigned int address) { return *(volatile unsigned int *)address; }
static int ram(unsigned int address, unsigned int size)
{
    unsigned int physical = address & ~0x40000000u;
    return address < 0x60000000u && physical >= 0x1000u && physical <= 0x20000000u - size && !(address & 3);
}

void FM_FlightSnapshot_sample(struct FM_FlightSnapshot *out)
{
    unsigned int i, core;
    /* UI current/pending/busy, system, physical focus/display/performance:
     * state.REGIONS and shared_ui_input_settings offsets. Read before init is 0. */
    out->header[FM_FLIGHT_LAYOUT_WORD] = FM_FLIGHT_LAYOUT_EXR2;
    out->header[10] = word(0x00cbd3e0); out->header[11] = word(0x00cbd3ec);
    out->header[12] = word(0x00cbf3a0); out->header[13] = word(0x00ca84e4);
    out->header[14] = word(0x00ca6d44); out->header[15] = word(0x00ca6de0);
    out->header[16] = word(0x00ca73dc);
    /* Kernel contexts' fixed scheduler pointers/clock words (context.h). */
    out->header[18] = word(0xfff0042c); out->header[19] = word(0xfff00a2c);
    out->header[20] = word(0xfff004c4); out->header[21] = word(0xfff00ac4);
    /* UI/REC/SYS state arrays and TCB tables: state.FSM_SYSTEMS/task_state. */
    for (i = 0; i < 165; ++i) out->ui[i] = ((volatile uint16_t *)0x015e4ebc)[i];
    for (i = 0; i < 98; ++i) out->rec[i] = ((volatile uint16_t *)0x01624240)[i];
    for (i = 0; i < 12; ++i) out->sys[i] = ((volatile uint16_t *)0x016fd1d4)[i];
    for (core = 0; core < 2; ++core) for (i = 0; i < 120; ++i) {
        unsigned int base = core ? 0x400edb18u : 0x4005db38u;
        unsigned int tcb = base + i * 0x38, state = word(tcb + 12), wait = word(tcb + 20);
        struct FM_FlightTaskSample *t = &out->tasks[core * 120 + i];
        t->state = state; t->priority = state >> 8; t->task = i + 1; t->cpu = core;
        if ((t->state & 2) && ram(wait, 4)) {
            t->wait = wait;
            if ((t->state == 0x12 || t->state == 0x32) && ram(wait, 12)) t->object = word(wait + 4);
        }
    }
}

static int storage_checkpoint(void)
{
    int result;
    FM_FlightRecorder_checkpoint(10, (unsigned int)storage_initialize_controller, 0);
    result = storage_initialize_controller();
    FM_FlightRecorder_checkpoint(11, (unsigned int)storage_initialize_controller, (unsigned int)result);
    return result;
}
static int record_checkpoint(int input)
{
    int result;
    FM_FlightRecorder_checkpoint(12, (unsigned int)record_open_service, (unsigned int)input);
    result = record_open_service(input);
    FM_FlightRecorder_checkpoint(13, (unsigned int)record_open_service, (unsigned int)result);
    return result;
}
static void configuration_checkpoint(void)
{
    FM_FlightRecorder_checkpoint(14, (unsigned int)initialize_cfgdata_ram, 0);
    initialize_cfgdata_ram();
    FM_FlightRecorder_checkpoint(15, (unsigned int)initialize_cfgdata_ram, 0);
}
static void subsystems_checkpoint(void)
{
    FM_FlightRecorder_checkpoint(16, (unsigned int)cpu_driver_initialize_subsystems, 0);
    cpu_driver_initialize_subsystems();
    FM_FlightRecorder_checkpoint(17, (unsigned int)cpu_driver_initialize_subsystems, 0);
    FM_FlightRecorder_start();
}
FM_HOOK_CALL(cpu_driver_initialize_services, storage_initialize_controller, 1, storage_checkpoint);
FM_HOOK_CALL(cpu_driver_initialize_services, record_open_service, 1, record_checkpoint);
FM_HOOK_CALL(cpu_driver_initialize_services, initialize_cfgdata_ram, 1, configuration_checkpoint);
FM_HOOK_CALL(cpu_driver_initialize_services, cpu_driver_initialize_subsystems, 1, subsystems_checkpoint);
