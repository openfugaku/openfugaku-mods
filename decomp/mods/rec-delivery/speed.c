#include "speed.h"
#include "flight.h"
#include "fm_event.h"
#include "fm_input.h"
#include "x70_menu.h"

struct FM_RecCommand {
    unsigned magic, sequence, benchmark_bytes;
    union {
        struct FM_RecSpeed speed;
        struct { unsigned seconds, heartbeat, wait_ms, power, hold, sample_seconds; } idle;
    };
};
X70_SHARED volatile struct FM_RecIdle FM_RecIdle_result;
X70_SHARED volatile struct FM_RecCommand FM_RecSpeed_request;
X70_SHARED volatile struct FM_RecSpeed FM_RecSpeed_config;
X70_SHARED volatile struct FM_RecResult FM_RecSpeed_result;
X70_SHARED volatile struct FM_RecFlight FM_RecFlight;

static int valid(const struct FM_RecSpeed *p)
{
    for (unsigned i = 0; i < FM_REC_TASKS; ++i)
        if (p->priorities.value[i] > 10) return 0;
    return p->read_bytes >= 8192 && p->read_bytes <= 2097152 && !(p->read_bytes & 511) &&
           p->frame_bytes >= 1024 && p->frame_bytes <= 131072 && !(p->frame_bytes & 511) &&
           p->buffers >= 1 && p->buffers <= 2 &&
           p->send_bytes >= 8192 && p->send_bytes <= 1048576 && !(p->send_bytes & 1023) &&
           p->low_water && p->low_water <= p->send_bytes && p->nodelay <= 1 && p->streaming <= 1 &&
           p->ptp_options <= 2 && p->wait_writable <= 1;
}

/* Same debug USB doorbell as usb-set-setting. No timer or wireless
 * discovery when idle. The host writes magic last and waits for sequence. */
static int command(unsigned code, unsigned operation, unsigned phase)
{
    static unsigned taken;
    (void)operation;
    if (code != 0x211u) return 0; /* AEAF_LOCK */
    if (taken) {
        if (code != taken) return 0;
        if (phase == FM_INPUT_KEY_RELEASE) taken = 0;
        return 1;
    }
    if (phase || FM_RecSpeed_request.magic != 0x44455053u) return 0;
    __sync_synchronize();
    struct FM_RecCommand request = FM_RecSpeed_request;
    FM_RecSpeed_request.magic = 0;
    if (!request.sequence || request.sequence == FM_RecSpeed_result.sequence) return 0;
    taken = code;
    unsigned bytes = request.benchmark_bytes;
    unsigned status = 1;
    if (bytes == FM_REC_IDLE_TEST) {
        struct FM_RecIdle trial = {
            .run = request.sequence, .seconds = request.idle.seconds, .heartbeat = request.idle.heartbeat,
            .wait_ms = request.idle.wait_ms, .power = request.idle.power, .hold = request.idle.hold
        };
        unsigned interval = request.idle.sample_seconds;
        if (trial.seconds && trial.seconds <= 3600 && trial.heartbeat < trial.seconds &&
            trial.wait_ms <= 5000 && trial.power <= 3 && trial.hold <= 1 &&
            (!interval || (FM_REC_BATTERY && interval <= 3600 && trial.seconds <= 360 * interval)))
            status = FM_RecDelivery_idleTest(&trial, interval) ? 0 : 2;
    } else if (bytes == ~0u || (bytes <= 67108864u && valid(&request.speed)))
        status = FM_RecDelivery_configure(&request.speed, request.sequence, bytes) ? 0 : 2;
    FM_RecSpeed_result.status = status;
    __sync_synchronize();
    FM_RecSpeed_result.sequence = request.sequence;
    return 1;
}

static void install(void)
{
    FM_RecSpeed_config = (struct FM_RecSpeed)FM_REC_DEFAULT_SPEED;
    (void)FM_Input_keyFilterRegister(command);
}
FM_ON(FM_BootScreenOn, install);
