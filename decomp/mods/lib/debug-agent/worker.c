/* The agent's own task: the network, one client at a time, and the file
 * writes the UI task must not wait for. */
#include <string.h>

#include "agent.h"
#include "files.h"
#include "fm_debug_platform.h"
#include "fm_psk_tls.h"
#include "log.h"
#include "protocol.h"
#include "randomness.h"
#include "requests.h"
#include "switch.h"

#define ADDRESS_PATH FM_DEBUG_FOLDER "XH2WIFI.TXT"
#define SETTLE_TICKS (5u * FM_DEBUG_TICKS_PER_SECOND)
#define PROVEN_TICKS (30u * FM_DEBUG_TICKS_PER_SECOND)
#define HANDSHAKE_TICKS (10u * FM_DEBUG_TICKS_PER_SECOND)
#define MESSAGE_TICKS (20u * FM_DEBUG_TICKS_PER_SECOND) /* one whole request or reply */
#define QUIET_CLIENT_TICKS (300u * FM_DEBUG_TICKS_PER_SECOND)
#define ALIVE_TICKS (60u * FM_DEBUG_TICKS_PER_SECOND)
#define FAILURES_BEFORE_DELAY 5u
#define DELAY_MS 30000u
#define CHORE_MS 500u
#define POLL_MS 200u /* between looks at whether a stock feature wants the radio */
#define RADIO_WAIT_MS 5000u
#define JOIN_PAUSE_MS 10000u /* after a join that failed, twice as long after each */
#define RELEASE_MS 2000u /* between attempts to give the network back, longer each time .. */
#define RELEASE_MOST_MS 64000u /* .. up to this, unless a stock feature is what they wait for */
#define JOB_LIMIT_TICKS (60u * FM_DEBUG_TICKS_PER_SECOND)

volatile uint32_t FM_DebugWorker_networkOff;
uint32_t FM_DebugWorker_ipv4;

static uint64_t tls_memory[FM_PSK_TLS_MEMORY_BYTES / 8u];
static int client = -1;
static uint32_t join_pause = JOIN_PAUSE_MS; /* after the next join that fails */
static int switch_set; /* since the worker last looked whether to join */
static uint32_t offs_at_join; /* FM_DebugSwitch_offs then */
static int network_held; /* what FM_DebugPlatform_networkDown has not given back, or 1 before it was asked */

/* Jobs for the UI task ------------------------------------------------------ */

int FM_DebugWorker_jobPending(void)
{
    const uint32_t state = FM_DebugShared_get(&FM_DebugShared_state.job_state);
    return state != FM_DEBUG_JOB_FREE && state != FM_DEBUG_JOB_DONE;
}

FM_DebugJob *FM_DebugWorker_job(FM_DebugJobKind kind)
{
    FM_DebugJob *job = &FM_DebugShared_state.job;

    if (FM_DebugWorker_jobPending())
        return 0;
    memset(job, 0, sizeof(*job));
    job->kind = kind;
    job->offs = offs_at_join;
    return job;
}

int FM_DebugWorker_runJob(uint32_t milliseconds)
{
    uint32_t *const state = &FM_DebugShared_state.job_state;
    const uint32_t begun = FM_DebugPlatform_ticks(), limit = milliseconds / 10u;

    FM_DebugShared_set(state, FM_DEBUG_JOB_POSTED);
    while (FM_DebugShared_get(state) != FM_DEBUG_JOB_DONE) {
        const uint32_t waited = FM_DebugPlatform_ticks() - begun;
        if (waited > limit && FM_DebugShared_take(state, FM_DEBUG_JOB_POSTED, FM_DEBUG_JOB_FREE))
            return FM_DEBUG_JOB_CANCELED;
        /* The UI task is inside it. The job stays the UI task's until it is done. */
        if (waited > limit + JOB_LIMIT_TICKS)
            return FM_DEBUG_JOB_UNFINISHED;
        FM_DebugPlatform_sleep(10);
    }
    return FM_DEBUG_JOB_RAN;
}

/* Housekeeping -------------------------------------------------------------- */

static int runs_committed(const FM_DeployRecord *record)
{
    FM_DebugChildStatus child;
    const FM_DeploySlot *slot = record->committed ? &record->slot[record->committed - 1u] : 0;

    return slot && FM_DebugChild_read(&child) == 0 && child.state == FM_DebugChildState_RUNNING &&
           child.source == FM_DebugChildSource_COMMITTED && child.slot + 1u == record->committed &&
           child.file_bytes == slot->bytes && memcmp(child.sha256, slot->sha256, sizeof(child.sha256)) == 0;
}

/* The user's word starts over: it lifts networkOff and ends the wait for the next join,
 * also when it sets the switch to what it was. */
static void follow_switch(void)
{
    static uint32_t seen;
    const uint32_t settings = FM_DebugSwitch_settings();
    if (settings == seen)
        return;
    seen = settings;
    FM_DebugWorker_networkOff = 0;
    join_pause = JOIN_PAUSE_MS;
    switch_set = 1;
}

static void chores(void)
{
    FM_DebugShared *shared = &FM_DebugShared_state;
    FM_Deploy *deploy = &shared->deploy;

    FM_DebugShared_set(&shared->worker_seen, FM_DebugPlatform_ticks());
    follow_switch();
    if (FM_DebugShared_get(&shared->boot) != FM_DebugBoot_SETTLED || FM_DebugFiles_poweringOff())
        return;
    /* Not one that has been saved since. */
    if (FM_DebugShared_take(&shared->drop_trial, 1, 0) && deploy->record.trial &&
        deploy->record.generation == FM_DebugShared_get(&shared->start_generation))
        FM_DebugLog_value("trial dropped:", FM_Deploy_dropTrial(deploy, deploy->record.generation));
    if (deploy->health == FM_DeployHealth_GOOD && deploy->record.committed &&
        !deploy->record.slot[deploy->record.committed - 1u].proven && FM_DebugAgent_steady(PROVEN_TICKS) &&
        runs_committed(&deploy->record))
        FM_DebugLog_value("payload proven:", FM_Deploy_prove(deploy));
}

/* The client ---------------------------------------------------------------- */

/* Off since the network session began, even if on again: a session ends with it. */
static int switched_off(void)
{
    return !FM_DebugSwitch_on() || FM_DebugSwitch_offs() != offs_at_join;
}

static int unwanted(void)
{
    return FM_DebugWorker_networkOff || switched_off() || FM_DebugFiles_poweringOff();
}

static int must_leave(void)
{
    return unwanted() || FM_DebugPlatform_networkBusy();
}

/* The wait for one handshake, request or reply as a whole: a client that sends or
 * takes a byte now and then does not stretch it. */
static struct {
    uint32_t from, ticks;
    int idle; /* waiting for a request that has not begun */
} limit;

static void allow(uint32_t ticks, int idle)
{
    limit.from = FM_DebugPlatform_ticks();
    limit.ticks = ticks;
    limit.idle = idle;
}

static int over(void)
{
    const uint32_t now = FM_DebugPlatform_ticks();
    FM_DebugShared_set(&FM_DebugShared_state.worker_seen, now);
    /* Not networkOff: the reply to the request that set it still goes out. */
    return FM_DebugPlatform_networkBusy() || switched_off() || FM_DebugFiles_poweringOff() ||
           now - limit.from > limit.ticks;
}

static int io_send(void *context, const uint8_t *data, uint32_t bytes)
{
    (void)context;
    while (!over()) {
        const int sent = FM_DebugPlatform_send(client, data, bytes, POLL_MS);
        if (sent > 0)
            return sent;
        if (sent != FM_DEBUG_SOCKET_WAIT)
            break;
    }
    return FM_PSK_TLS_CLOSED;
}

static int io_receive(void *context, uint8_t *data, uint32_t bytes)
{
    int received;

    (void)context;
    if (over())
        return FM_PSK_TLS_CLOSED;
    received = FM_DebugPlatform_receive(client, data, bytes, POLL_MS);
    if (received > 0) {
        if (limit.idle)
            allow(MESSAGE_TICKS, 0);
        return received;
    }
    return received == FM_DEBUG_SOCKET_WAIT ? FM_PSK_TLS_AGAIN : FM_PSK_TLS_CLOSED;
}

static int handshake(void)
{
    static const FM_PskTlsIo io = {io_send, io_receive, 0};
    int status;

    allow(HANDSHAKE_TICKS, 0);
    status = FM_PskTls_open(&io);
    if (!status) {
        do {
            chores();
            status = FM_PskTls_handshake();
        } while (status == FM_PSK_TLS_AGAIN && !over());
    }
    if (status)
        FM_DebugLog_value("client not accepted:", FM_PskTls_lastError());
    return status;
}

/* All of `bytes`, or nonzero when the session is over. */
static int receive_all(void *data, uint32_t bytes)
{
    uint8_t *out = data;
    while (bytes) {
        const int count = FM_PskTls_read(out, bytes);
        if (count > 0) {
            out += count;
            bytes -= (uint32_t)count;
            continue;
        }
        if (count != FM_PSK_TLS_AGAIN)
            return -1;
        chores();
        if (over())
            return -1;
    }
    return 0;
}

static int send_all(const void *data, uint32_t bytes)
{
    const uint8_t *from = data;

    allow(MESSAGE_TICKS, 0);
    while (bytes) {
        const int count = FM_PskTls_write(from, bytes);
        if (count <= 0)
            return -1;
        from += count;
        bytes -= (uint32_t)count;
    }
    return 0;
}

static void serve_client(void)
{
    static struct {
        FM_DebugReply reply;
        uint8_t data[FM_DEBUG_DATA_BYTES];
    } out;
    static uint8_t in[FM_DEBUG_DATA_BYTES + 1u] __attribute__((aligned(16)));
    FM_DebugRequest request;

    while (!must_leave()) {
        allow(QUIET_CLIENT_TICKS, 1);
        if (receive_all(&request, sizeof(request)) != 0 || request.magic != FM_DEBUG_REQUEST_MAGIC ||
            request.size > FM_DEBUG_DATA_BYTES || receive_all(in, request.size) != 0 || must_leave())
            break;
        in[request.size] = 0;
        memset(&out.reply, 0, sizeof(out.reply));
        out.reply.magic = FM_DEBUG_REPLY_MAGIC;
        out.reply.tag = request.tag;
        out.reply.status = FM_DebugRequests_answer(&request, in, out.data, &out.reply.size, &out.reply.value);
        if (send_all(&out, (uint32_t)sizeof(out.reply) + out.reply.size) != 0)
            break;
        chores();
    }
    memset(in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));
}

/* The network --------------------------------------------------------------- */

static void halt(void *context)
{
    (void)context;
    FM_DebugLog_text("TLS memory damaged: debugging stops until the next start");
    FM_DebugShared_set(&FM_DebugShared_state.client, 0);
    for (;;)
        FM_DebugPlatform_sleep(1000);
}

static int start_tls(void)
{
    static int started;
    static const FM_PskTlsConfig config = {FM_DebugShared_state.config.key, FM_DEBUG_IDENTITY,
                                           FM_DebugRandomness_draw, halt, 0};

    if (started)
        return 0;
    if (FM_DebugRandomness_prepare())
        return -1;
    if (FM_PskTls_start(tls_memory, sizeof(tls_memory), &config) != 0) {
        FM_DebugLog_value("TLS did not start:", FM_PskTls_lastError());
        return -1;
    }
    started = 1;
    return 0;
}

static void write_address(void)
{
    char text[32];
    uint32_t at = 0;
    for (int shift = 24; shift >= 0; shift -= 8) {
        const uint32_t part = FM_DebugWorker_ipv4 >> shift & 255u;
        if (part >= 100u)
            text[at++] = (char)('0' + part / 100u);
        if (part >= 10u)
            text[at++] = (char)('0' + part / 10u % 10u);
        text[at++] = (char)('0' + part % 10u);
        text[at++] = shift ? '.' : '\n';
    }
    const int status = FM_DebugFiles_write(ADDRESS_PATH, text, at);
    if (status != FM_DEBUG_FILE_OK)
        FM_DebugLog_value("address file not written:", status);
}

/* Before anything that powers or configures the radio. The UI task puts off the
 * automatic power-off only while it can take the radio itself, so neither ever
 * happens during the other. Nonzero when the UI task did not give it back. */
static int begin_radio_change(void)
{
    uint32_t *const radio = &FM_DebugShared_state.radio;
    for (uint32_t waited = 0; !FM_DebugShared_take(radio, FM_DEBUG_RADIO_FREE, FM_DEBUG_RADIO_CHANGING);
         waited += 10u) {
        if (waited >= RADIO_WAIT_MS) {
            FM_DebugLog_text("the UI task keeps the radio");
            return -1;
        }
        FM_DebugPlatform_sleep(10);
    }
    return 0;
}

static void end_radio_change(void)
{
    FM_DebugShared *shared = &FM_DebugShared_state;
    FM_DebugShared_set(&shared->radio_settled, FM_DebugPlatform_ticks());
    FM_DebugShared_set(&shared->radio_changed, 1);
    FM_DebugShared_set(&shared->radio, FM_DEBUG_RADIO_FREE);
}

/* Until the network has to go. */
static void listen_for_clients(int listener)
{
    const FM_DebugConfig *config = &FM_DebugShared_state.config;
    const uint32_t patience = config->idle_minutes * 60u * FM_DEBUG_TICKS_PER_SECOND;
    uint32_t last_client = FM_DebugPlatform_ticks(), checked = last_client, failures = 0;

    while (!must_leave()) {
        const uint32_t now = FM_DebugPlatform_ticks();
        chores();
        if (patience && now - last_client > patience) {
            FM_DebugLog_text("no client for a while");
            FM_DebugWorker_networkOff = 1;
            return;
        }
        if (now - checked > ALIVE_TICKS) {
            checked = now;
            if (!FM_DebugPlatform_networkAlive()) {
                FM_DebugLog_text("network lost");
                return;
            }
        }
        client = FM_DebugPlatform_accept(listener, POLL_MS);
        if (client == FM_DEBUG_SOCKET_WAIT)
            continue;
        if (client < 0) {
            FM_DebugLog_value("accept failed:", client);
            return;
        }
        if (handshake() == 0) {
            FM_DebugLog_text("client connected");
            failures = 0;
            FM_DebugShared_set(&FM_DebugShared_state.client, 1);
            serve_client();
            FM_DebugShared_set(&FM_DebugShared_state.client, 0);
            FM_DebugLog_text("client gone");
            last_client = FM_DebugPlatform_ticks();
        } else {
            ++failures;
        }
        allow(MESSAGE_TICKS, 0);
        FM_PskTls_close();
        FM_DebugPlatform_closeSocket(client);
        client = -1;
        for (uint32_t waited = 0; failures >= FAILURES_BEFORE_DELAY && waited < DELAY_MS && !must_leave();
             waited += POLL_MS)
            FM_DebugPlatform_sleep(POLL_MS);
    }
}

/* Give back what the last join took, so far as that is possible now. */
static void leave_network(void)
{
    static int reported;

    /* Stock turns off what is up by itself, and this would come between. */
    while (FM_DebugFiles_poweringOff())
        FM_DebugPlatform_sleep(1000);
    while (begin_radio_change())
        chores();
    network_held = FM_DebugPlatform_networkDown(FM_DebugFiles_poweringOff);
    end_radio_change();
    if (network_held != reported) {
        reported = network_held;
        FM_DebugLog_value("network: still held", network_held);
    }
}

static int network_session(void)
{
    const FM_DebugConfig *config = &FM_DebugShared_state.config;
    int step, listener = -1;

    if (begin_radio_change())
        return 0;
    network_held = 1;
    step = FM_DebugPlatform_networkUp(&config->network, config->port, unwanted, &FM_DebugWorker_ipv4);
    end_radio_change();
    FM_DebugLog_value("network: step", step);
    if (step == 0 && !must_leave()) {
        if (start_tls() == 0)
            listener = FM_DebugPlatform_listen(config->port);
        FM_DebugLog_value("listening:", listener);
    }
    if (listener >= 0) {
        write_address();
        listen_for_clients(listener);
        FM_DebugPlatform_closeSocket(listener);
    }
    FM_DebugWorker_ipv4 = 0;
    leave_network();
    return listener >= 0;
}

/* Until then, or until the user sets the switch. */
static void rest(uint32_t milliseconds)
{
    for (uint32_t waited = 0; waited < milliseconds && !switch_set; waited += CHORE_MS) {
        FM_DebugPlatform_sleep(CHORE_MS);
        chores();
    }
}

void FM_DebugWorker_run(void)
{
    const FM_DebugShared *shared = &FM_DebugShared_state;
    uint32_t release = RELEASE_MS;

    for (;;) {
        switch_set = 0;
        offs_at_join = FM_DebugSwitch_offs();
        if (network_held) {
            rest(release);
            leave_network();
            release = FM_DebugPlatform_networkBusy() ? RELEASE_MS : release * 2u;
            if (release > RELEASE_MOST_MS)
                release = RELEASE_MOST_MS;
            continue;
        }
        release = RELEASE_MS;
        /* networkBusy also when the network is off: asking is how the platform learns what stock
         * does with the radio. The UI task has to be past its start and turning before it changes. */
        if (FM_DebugPlatform_networkBusy() || !shared->config.network_on || unwanted() ||
            !FM_DebugAgent_steady(SETTLE_TICKS)) {
            rest(CHORE_MS);
            continue;
        }
        if (network_session()) {
            join_pause = JOIN_PAUSE_MS;
        } else {
            rest(join_pause);
            join_pause = join_pause < 160000u ? join_pause * 2u : join_pause;
        }
    }
}
