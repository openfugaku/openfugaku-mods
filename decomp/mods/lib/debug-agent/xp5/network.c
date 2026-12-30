#include <string.h>

#include "../include/fm_debug_platform.h"
#include "scripts.h"
#include "stock.h"

#define COMMAND_BYTES 0x800u /* stock refuses longer ones */
#define REPLY_BYTES 0x800u
#define PART_BYTES 1024u
#define CHANNEL_WAIT_MS 40000u
#define SETTLE_AFTER_POWER_OFF_MS 3000u
#define JOIN_WAIT_MS 75000u
#define LEAVE_WAIT_MS 8000u /* for its processes to end .. */
#define LEAVE_ASK_MS 2000u  /* .. for so long by being asked to */
#define LEAVE_PASS_MS 300u
#define PROFILES 16u
/* Without the /tmp/fmd that FM_DEBUG_SCRIPT_DOWN takes for a process of the join: */
#define DOWN_PATH "/tmp/fm_down.sh"
#define JOIN_PATH "/tmp/fm_join"
#define SHELL_OUTPUT "/tmp/fm_shell.out"

/* STEP_JOIN + 1: supplicant, 2: association, 3: address, 4: firewall. */
enum { STEP_BUSY = 1, STEP_LINUX, STEP_DRIVER, STEP_FILES, STEP_JOIN = 10 };

static char command[COMMAND_BYTES], reply[REPLY_BYTES];
static uint32_t length, asked;
static uint32_t join_number; /* the last join's: that of the command that began it */
/* Linux was started by the agent or by a stock feature. Otherwise it is a mod payload's. */
static int linux_known;
static int (*stop)(void); /* the caller's word that nothing more begins */
/* What the agent has taken and not given back. */
static struct {
    int processes; /* and files, with the passphrase in one */
    int rule;      /* the firewall's */
    int driver, power;
} held;

static int still_held(void)
{
    return (held.processes ? FM_DEBUG_HELD_PROCESSES : 0) | (held.rule ? FM_DEBUG_HELD_RULE : 0) |
           (held.driver ? FM_DEBUG_HELD_DRIVER : 0) | (held.power ? FM_DEBUG_HELD_POWER : 0);
}

/* While stock sends its calls to the other Linux, that of an attached grip, the agent's would
 * go there too. So it makes none, and what it holds in the camera's own stays held. */
int FM_DebugPlatform_networkBusy(void)
{
    const int busy = wireless_system_state || wireless_function || wireless_menu_state || linux_transport;
    if (busy)
        linux_known = 1;
    return busy;
}

static int given_up(void)
{
    return FM_DebugPlatform_networkBusy() || stop();
}

/* Commands ---------------------------------------------------------------------- */

static void add(const char *text)
{
    while (*text && length < sizeof(command))
        command[length++] = *text++;
}

static void add_number(uint32_t value)
{
    char digits[12];
    int at = (int)sizeof(digits) - 1;
    digits[at] = 0;
    do {
        digits[--at] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    add(digits + at);
}

/* Any bytes as printf escapes: neither the shell nor printf sees a special one. */
static void add_bytes(const uint8_t *bytes, uint32_t count)
{
    for (uint32_t i = 0; i < count; ++i) {
        const char escape[5] = {'\\', (char)('0' + (bytes[i] >> 6)), (char)('0' + (bytes[i] >> 3 & 7)),
                                (char)('0' + (bytes[i] & 7)), 0};
        add(escape);
    }
}

/* Each command starts its output with a number of its own, because stock leaves
 * the previous answer in place when a call fails. */
static void begin(void)
{
    length = 0;
    add("echo ");
    add_number(++asked);
    add(";");
}

/* The output after the number, or 0. */
static const char *run(void)
{
    uint32_t value = 0;
    const char *text = reply;

    if (length >= sizeof(command) || !linux_channel || linux_transport || (stop && stop()))
        return 0;
    command[length] = 0;
    reply[0] = 0;
    linux_shell(command, reply, sizeof(reply));
    reply[sizeof(reply) - 1u] = 0;
    memset(command, 0, sizeof(command));
    while (*text >= '0' && *text <= '9')
        value = value * 10u + (uint32_t)(*text++ - '0');
    return *text == '\n' && value == asked ? text + 1 : 0;
}

static int write_script(const char *path, const char *script)
{
    const char *answer;
    begin();
    add("printf %s '");
    add(script);
    /* Never into a file that a late command may be reading. */
    add("' >");
    add(path);
    add(".new&&chmod 700 ");
    add(path);
    add(".new&&mv ");
    add(path);
    add(".new ");
    add(path);
    add("&&echo OK");
    answer = run();
    return answer && strncmp(answer, "OK", 2) == 0;
}

int FM_DebugPlatform_shell(const char *text, char *out, uint32_t bytes)
{
    uint32_t count = 0, part = 0;
    int whole = 1;

    /* Through a file, since one answer holds at most 1.6 KB. */
    begin();
    add("{ ");
    add(text);
    add("\n} >" SHELL_OUTPUT " 2>&1 </dev/null");
    if (!run())
        return -1;
    out[0] = 0;
    while (whole && count + PART_BYTES < bytes) {
        const char *answer;
        uint32_t got;
        begin();
        add("dd if=" SHELL_OUTPUT " bs=1024 count=1 skip=");
        add_number(part++);
        add(" 2>/dev/null");
        answer = run();
        if (!answer)
            return -1;
        got = (uint32_t)strlen(answer);
        memcpy(out + count, answer, got + 1u);
        count += got;
        whole = got == PART_BYTES;
    }
    return 0;
}

int FM_DebugPlatform_urandom(uint8_t out[32])
{
    const char *answer;
    begin();
    add("dd if=/dev/urandom bs=32 count=1 2>/dev/null|hexdump -v -e '1/1 \"%02x\"'");
    answer = run();
    if (!answer || strlen(answer) < 64u)
        return -1;
    for (uint32_t i = 0; i < 64u; ++i) {
        const char c = answer[i];
        const uint32_t digit = c >= 'a' ? (uint32_t)(c - 'a') + 10u : (uint32_t)(c - '0');
        out[i / 2u] = (uint8_t)(out[i / 2u] << 4 | (digit & 15u));
    }
    return 0;
}

/* The station ---------------------------------------------------------------------- */

int FM_DebugPlatform_savedPassphrase(FM_DebugNetwork *network)
{
    uint32_t profile[0x8c / 4];
    const uint8_t *name = (const uint8_t *)&profile[3], *key = (const uint8_t *)&profile[13];
    int found = -1;

    for (uint32_t i = 1; i <= PROFILES && found; ++i) {
        const uint32_t bytes = (wireless_profile_read(profile, i), profile[12]);
        if (profile[1] != 0 || profile[2] != network->name_bytes || memcmp(name, network->name, network->name_bytes) ||
            bytes < 8u || bytes > FM_DEBUG_PASSPHRASE)
            continue;
        memcpy(network->passphrase, key, bytes);
        network->passphrase[bytes] = 0;
        found = 0;
    }
    memset(profile, 0, sizeof(profile));
    return found;
}

/* 0, or the step that failed. Powering the module on resets it, so it has to be off: stock
 * counts who has it on. Linux keeps running after a power-off and its channel stays set. */
static int start_linux(void)
{
    const int ran = linux_channel != 0;

    if (wireless_module_claims[0] || (ran && !linux_known))
        return STEP_BUSY;
    held.power = 1;
    linux_known = 1;
    network_power_on();
    linux_link_start();
    if (ran)
        FM_DebugPlatform_sleep(SETTLE_AFTER_POWER_OFF_MS);
    for (uint32_t waited = 0; !linux_channel; waited += 100u) {
        if (waited >= CHANNEL_WAIT_MS)
            return STEP_LINUX;
        if (given_up())
            return STEP_BUSY;
        FM_DebugPlatform_sleep(100);
    }
    return 0;
}

/* The driver is loaded, as far as is known. */
static int driver_loaded(void)
{
    const char *answer;
    begin();
    add("[ -e /sys/class/net/wlan0 ]&&echo YES||echo NO");
    answer = run();
    return !answer || strncmp(answer, "NO", 2) != 0;
}

/* The join that begins now is the current one. */
static int number_join(void)
{
    const char *answer;
    begin();
    join_number = asked;
    add(FM_DEBUG_SCRIPT_LOCK "read N 2>/dev/null <" JOIN_PATH ";[ ${N:-0} -lt ");
    add_number(join_number);
    add(" ]&&echo ");
    add_number(join_number);
    add(" >" JOIN_PATH "&&echo OK");
    answer = run();
    return answer && strncmp(answer, "OK", 2) == 0;
}

/* mode=0: a client of an access point. The agent never makes a network itself. */
static int write_network(const FM_DebugNetwork *network)
{
    const char *answer;
    begin();
    add(FM_DEBUG_SCRIPT_LOCK "[ \"$(cat " JOIN_PATH ")\" = ");
    add_number(join_number);
    add(" ]||exit;umask 077;printf 'ctrl_interface=/var/run/wpa_supplicant\\nnetwork={\\nssid=");
    for (uint32_t i = 0; i < network->name_bytes; ++i) {
        const char hex[3] = {"0123456789abcdef"[network->name[i] >> 4], "0123456789abcdef"[network->name[i] & 15u], 0};
        add(hex);
    }
    add("\\npsk=\"");
    add_bytes((const uint8_t *)network->passphrase, (uint32_t)strlen(network->passphrase));
    add("\"\\nmode=0\\nkey_mgmt=WPA-PSK\\nscan_ssid=1\\n}\\n' >/tmp/fmd.conf&&echo OK");
    answer = run();
    return answer && strncmp(answer, "OK", 2) == 0;
}

static int parse_address(const char *text, uint32_t *address)
{
    uint32_t value = 0, part = 0, dots = 0, digits = 0;
    for (; (*text >= '0' && *text <= '9') || *text == '.'; ++text) {
        if (*text == '.') {
            value = value << 8 | part;
            part = 0;
            ++dots;
        } else {
            part = part * 10u + (uint32_t)(*text - '0');
            ++digits;
        }
        if (part > 255u)
            return -1;
    }
    *address = value << 8 | part;
    return dots == 3u && digits >= 4u && *address ? 0 : -1;
}

/* 0, or the step that failed. */
static int join(uint16_t port, uint32_t *address)
{
    const char *answer;

    begin();
    add("(sh /tmp/fmd_up.sh ");
    add_number(port);
    add(" ");
    add_number(join_number);
    add(" >/dev/null 2>&1 </dev/null &);echo OK");
    if (!run())
        return STEP_JOIN;
    for (uint32_t waited = 0; waited < JOIN_WAIT_MS; waited += 500u) {
        const char *line;
        FM_DebugPlatform_sleep(500);
        if (given_up())
            return STEP_JOIN;
        begin();
        add("grep -e ^UP -e ^FAIL /tmp/fmd.txt 2>/dev/null");
        answer = run();
        if (!answer)
            return STEP_JOIN;
        line = strstr(answer, "UP ");
        if (line)
            return parse_address(line + 3, address) ? STEP_JOIN : 0;
        line = strstr(answer, "FAIL ");
        if (line)
            return STEP_JOIN + (line[5] - '0');
    }
    return STEP_JOIN;
}

/* The radio can become a stock feature's between any two of these. */
int FM_DebugPlatform_networkUp(const FM_DebugNetwork *network, uint16_t port, int (*unwanted)(void),
                               uint32_t *address)
{
    int step;

    stop = unwanted;
    if (still_held() || given_up())
        return STEP_BUSY;
    step = start_linux();
    if (step)
        return step;
    if (driver_loaded() || given_up())
        return STEP_BUSY; /* something else has it */
    held.driver = 1;
    if (network_configure(0, 1) != 0)
        return STEP_DRIVER;
    held.processes = held.rule = 1;
    if (!write_script(DOWN_PATH, FM_DEBUG_SCRIPT_DOWN) || !write_script("/tmp/fmd_up.sh", FM_DEBUG_SCRIPT_UP) ||
        !write_script("/tmp/fmd_ip.sh", FM_DEBUG_SCRIPT_ADDRESS) || !number_join() || !write_network(network))
        return given_up() ? STEP_BUSY : STEP_FILES;
    if (given_up())
        return STEP_BUSY;
    return join(port, address);
}

int FM_DebugPlatform_networkAlive(void)
{
    const char *answer;
    begin();
    add("wpa_cli -p /var/run/wpa_supplicant -i wlan0 status 2>/dev/null|grep -c ^wpa_state=COMPLETED");
    answer = run();
    return answer && *answer == '1';
}

/* End the join's processes and delete its rule. What Linux does not say is gone stays held. */
static void end_join(void)
{
    const uint32_t start = FM_DebugPlatform_ticks();
    while (linux_channel && !linux_transport && !stop()) {
        const uint32_t waited = (FM_DebugPlatform_ticks() - start) * 10u;
        const char *answer;
        begin();
        add("[ -f " DOWN_PATH " ]||{ echo DOWN;exit;};sh " DOWN_PATH);
        add(waited >= LEAVE_ASK_MS || FM_DebugPlatform_networkBusy() ? " 9 " : " 15 ");
        add_number(join_number);
        add(" ");
        add_number(asked);
        add(" 2>/dev/null");
        answer = run();
        held.processes = !answer || !strstr(answer, "DOWN");
        held.rule = !answer || strstr(answer, "RULE") || strstr(answer, "STILL");
        if (!held.processes || waited >= LEAVE_WAIT_MS)
            return;
        FM_DebugPlatform_sleep(LEAVE_PASS_MS);
    }
}

/* The agent's own processes and rule go in any case. While a stock feature has the radio, the
 * driver and the module are left to it; what it has not switched off by its end is still the
 * agent's to give back. The driver and the module go as in stock's network_teardown, but the
 * module stays on under a driver that did not unload, so that asking again is safe. */
int FM_DebugPlatform_networkDown(int (*to_stop)(void))
{
    stop = to_stop;
    if ((held.processes || held.rule) && linux_channel)
        end_join();
    if (given_up())
        return still_held();
    if (!wireless_module_claims[0])
        held.driver = held.power = 0;
    if (held.processes && linux_channel)
        return still_held(); /* the driver does not unload under them */
    if (held.driver && linux_channel) {
        (void)linux_driver_remove(0);
        held.driver = driver_loaded();
        if (held.driver)
            return still_held();
    }
    if (given_up())
        return still_held();
    if (held.power && wireless_module_claims[0])
        network_power_off(); /* needs no Linux */
    held.power = 0;
    return still_held();
}
