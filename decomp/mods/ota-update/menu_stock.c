/* UPDATES in the stock SET-UP menu, for a body whose build has no Focalized
 * UI and so no FUJIMOD SET-UP page (the X-T10). It runs the same Wi-Fi and
 * update jobs as that page's CHECK FOR UPDATES (lib/fujimod-setup/updates,
 * through updates.c): SEARCH NETWORKS and JOIN NETWORK join a station
 * network, CHECK FOR UPDATE asks the update server, DOWNLOAD writes the new
 * release into FUJIMOD/SYSTEM on the SD card, and RESTART TO UPDATE restarts
 * the camera into it. DOWNLOAD and RESTART TO UPDATE ask first, with CANCEL
 * selected. Leaving UPDATES (BACK, or closing the menu) ends the jobs as the
 * Focalized page does: a check or download stops (a partial download resumes
 * next time) and Wi-Fi turns off. */
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_dialog.h"
#include "fm_event.h"
#include "fm_work.h"
#include "fm_camera_state.h"
#include "fm_setup.h"

extern struct x70_menu_node ui_setup_menu_node;

#define KEY_BACK 9u

extern const struct x70_menu_item FM_updates_page, FM_updates_networks;

static char wifi_text[FM_SETUP_SSID_BYTES];
static char update_text[24];
static char error_text[16];
/* A start the job refused, shown until the next try. */
static int start_error;

static char *put(char *at, char *end, const char *text)
{
    while (text && *text && at < end)
        *at++ = *text++;
    return at;
}

static char *put_number(char *at, char *end, int number)
{
    char digits[11];
    unsigned int value = number < 0 ? 0u - (unsigned int)number : (unsigned int)number;
    int count = 0;
    if (number < 0 && at < end)
        *at++ = '-';
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && count < (int)sizeof digits);
    while (count && at < end)
        *at++ = digits[--count];
    return at;
}

static int update_running(const struct FM_SetupState *s)
{
    return s->update == FM_SETUP_UPDATE_CHECKING || s->update == FM_SETUP_UPDATE_DOWNLOADING;
}

static int wifi_running(const struct FM_SetupState *s)
{
    return s->wifi == FM_SETUP_WIFI_SCANNING || s->wifi == FM_SETUP_WIFI_JOINING;
}

static int busy(const struct FM_SetupState *s)
{
    return update_running(s) || wifi_running(s);
}

/* The page posts its own redraws: a job's result arrives on another task. */
static void refresh(int result)
{
    start_error = result < 0 ? result : 0;
    x70_menu_redraw();
}

static const char *version_value(const struct x70_menu_item *item)
{
    const struct FM_SetupState *s = FM_Setup_state();
    (void)item;
    return s->build.version[0] ? s->build.version : "UNKNOWN";
}

static const char *wifi_value(const struct x70_menu_item *item)
{
    const struct FM_SetupState *s = FM_Setup_state();
    char *at = wifi_text, *end = wifi_text + sizeof wifi_text - 1;
    (void)item;
    switch (s->wifi) {
    case FM_SETUP_WIFI_SCANNING: at = put(at, end, "SEARCHING"); break;
    case FM_SETUP_WIFI_JOINING: at = put(at, end, "JOINING"); break;
    case FM_SETUP_WIFI_CONNECTED: at = put(at, end, s->ssid[0] ? s->ssid : "CONNECTED"); break;
    case FM_SETUP_WIFI_FAILED: at = put(at, end, "FAILED"); break;
    default: at = put(at, end, "OFF"); break;
    }
    *at = '\0';
    return wifi_text;
}

static unsigned int kilobytes(uint32_t bytes)
{
    return (unsigned int)((bytes + 1023u) / 1024u);
}

static const char *update_value(const struct x70_menu_item *item)
{
    const struct FM_SetupState *s = FM_Setup_state();
    char *at = update_text, *end = update_text + sizeof update_text - 1;
    (void)item;
    switch (s->update) {
    case FM_SETUP_UPDATE_CHECKING: at = put(at, end, "CHECKING"); break;
    case FM_SETUP_UPDATE_UP_TO_DATE: at = put(at, end, "UP TO DATE"); break;
    case FM_SETUP_UPDATE_AVAILABLE:
        at = put(at, end, s->release.version[0] ? s->release.version : "AVAILABLE");
        break;
    case FM_SETUP_UPDATE_DOWNLOADING: {
        uint32_t done = 0, size = 0;
        unsigned int index;
        for (index = 0; index < s->file_count && index < FM_SETUP_FILES; ++index) {
            done += s->files[index].done;
            size += s->files[index].size;
        }
        at = put_number(at, end, (int)kilobytes(done));
        at = put(at, end, "/");
        at = put_number(at, end, (int)kilobytes(size));
        at = put(at, end, " KB");
        break;
    }
    case FM_SETUP_UPDATE_DOWNLOADED: at = put(at, end, "READY"); break;
    case FM_SETUP_UPDATE_FAILED: at = put(at, end, "FAILED"); break;
    default: at = put(at, end, "NOT CHECKED"); break;
    }
    *at = '\0';
    return update_text;
}

/* The failed step's own code; OK on the row shows what it means. */
static const struct FM_SetupError *shown_error(const struct FM_SetupState *s)
{
    if (s->update == FM_SETUP_UPDATE_FAILED && s->update_error.failure != FM_SETUP_FAILURE_NONE)
        return &s->update_error;
    if (s->wifi == FM_SETUP_WIFI_FAILED && s->wifi_error.failure != FM_SETUP_FAILURE_NONE)
        return &s->wifi_error;
    return 0;
}

static int error_shown(const struct x70_menu_item *item)
{
    (void)item;
    return start_error != 0 || shown_error(FM_Setup_state()) != 0;
}

static const char *error_value(const struct x70_menu_item *item)
{
    const struct FM_SetupError *error = shown_error(FM_Setup_state());
    char *at = error_text, *end = error_text + sizeof error_text - 1;
    (void)item;
    if (error) {
        at = put_number(at, end, (int)error->failure);
        at = put(at, end, "/");
        at = put_number(at, end, (int)error->code);
    } else {
        at = put_number(at, end, start_error);
    }
    *at = '\0';
    return error_text;
}

static int show_error(const struct x70_menu_item *item, int event)
{
    const struct FM_SetupError *error = shown_error(FM_Setup_state());
    (void)item;
    (void)event;
    if (error && error->text[0])
        (void)x70_dialog_message(error->text);
    return 1;
}

/* Display rows take OK and do nothing. */
static int shown_only(const struct x70_menu_item *item, int event)
{
    (void)item;
    (void)event;
    return 1;
}

static int search_shown(const struct x70_menu_item *item)
{
    (void)item;
    return !busy(FM_Setup_state());
}

static int search(const struct x70_menu_item *item, int event)
{
    (void)item;
    (void)event;
    if (!busy(FM_Setup_state()))
        refresh(FM_Setup_scan());
    return 1;
}

static int networks_shown(const struct x70_menu_item *item)
{
    const struct FM_SetupState *s = FM_Setup_state();
    (void)item;
    return s->network_count > 0 && !busy(s);
}

static int check_shown(const struct x70_menu_item *item)
{
    const struct FM_SetupState *s = FM_Setup_state();
    (void)item;
    return s->wifi == FM_SETUP_WIFI_CONNECTED && !update_running(s) &&
           s->update != FM_SETUP_UPDATE_DOWNLOADED;
}

static int check(const struct x70_menu_item *item, int event)
{
    (void)event;
    if (check_shown(item))
        refresh(FM_Setup_check());
    return 1;
}

static int download_shown(const struct x70_menu_item *item)
{
    const struct FM_SetupState *s = FM_Setup_state();
    (void)item;
    return s->update == FM_SETUP_UPDATE_AVAILABLE && s->wifi == FM_SETUP_WIFI_CONNECTED;
}

static void download_confirmed(int ok)
{
    if (ok && download_shown(0))
        refresh(FM_Setup_download());
}

static int ask_download(const struct x70_menu_item *item, int event)
{
    (void)event;
    if (download_shown(item)) {
        start_error = 0;
        (void)x70_dialog_confirm2("UPDATES", "DOWNLOAD THE UPDATE?", "TO THE SD CARD",
                                  download_confirmed);
    }
    return 1;
}

static int cancel_shown(const struct x70_menu_item *item)
{
    (void)item;
    return update_running(FM_Setup_state());
}

static int cancel(const struct x70_menu_item *item, int event)
{
    (void)item;
    (void)event;
    if (update_running(FM_Setup_state()))
        refresh(FM_Setup_cancel());
    return 1;
}

static int restart_shown(const struct x70_menu_item *item)
{
    (void)item;
    return FM_Setup_state()->update == FM_SETUP_UPDATE_DOWNLOADED;
}

static void restart_confirmed(int ok)
{
    if (ok && restart_shown(0))
        refresh(FM_Setup_restart());
}

static int ask_restart(const struct x70_menu_item *item, int event)
{
    (void)event;
    if (restart_shown(item)) {
        start_error = 0;
        (void)x70_dialog_confirm2("UPDATES", "RESTART TO UPDATE?", "KEEP THE CAMERA ON",
                                  restart_confirmed);
    }
    return 1;
}

/* ---- JOIN NETWORK: one row per network the last search found ---------- */

static const struct FM_SetupNetwork *network_at(const struct x70_menu_item *item)
{
    const struct FM_SetupState *s = FM_Setup_state();
    const unsigned int index = (unsigned int)item->key;
    return index < s->network_count ? &s->networks[index] : 0;
}

static int network_shown(const struct x70_menu_item *item)
{
    return network_at(item) != 0;
}

static const char *network_label(const struct x70_menu_item *item)
{
    const struct FM_SetupNetwork *network = network_at(item);
    return network ? network->ssid : "";
}

static const char *network_value(const struct x70_menu_item *item)
{
    const struct FM_SetupNetwork *network = network_at(item);
    if (!network)
        return "";
    if (network->saved)
        return "SAVED";
    return network->secured ? "PASSWORD" : "OPEN";
}

/* A saved or open network joins at once; one that needs a password asks for
 * it on the keyboard first. The result shows on the UPDATES page. */
static int join(const struct x70_menu_item *item, int event)
{
    const struct FM_SetupNetwork *network = network_at(item);
    (void)event;
    if (!network || busy(FM_Setup_state()))
        return 1;
    if (network->secured && !network->saved)
        refresh(FM_Setup_askPassword(network->ssid));
    else
        refresh(FM_Setup_join(network->ssid, 0));
    return 1;
}

/* ---- Leaving, redraws ------------------------------------------------- */

/* lib/menu-dialog takes keys only through the page that shows it: while a
 * confirmation is open, every key goes to it first. */
static int networks_input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    (void)item;
    return x70_dialog_input(key, phase) != -1 ? 0 : -1;
}

static void leave_jobs(void)
{
    start_error = 0;
    (void)FM_Setup_cancel();
    FM_Setup_closeUpdates();
}

/* BACK from UPDATES to the SET-UP list ends the jobs, as leaving CHECK FOR
 * UPDATES does on the Focalized page; JOIN NETWORK is inside UPDATES. */
static int page_input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    if (x70_dialog_input(key, phase) != -1)
        return 0;
    if (key == KEY_BACK && phase == X70_MENU_KEY_PRESS && x70_menu_item_active(item))
        leave_jobs();
    return -1;
}

/* Closing the menu for live view or playback from inside UPDATES. The mode
 * also changes during startup, before the menu code that ending the jobs
 * redraws is loaded, so the check runs as overlay-phase work. */
X70_SHARED static volatile int inside;
static void leave_on_mode_change(void)
{
    int mode = FM_CameraState_mode();
    if (inside && (mode == FM_CAMERA_STATE_REC || mode == FM_CAMERA_STATE_PLAYBACK)) {
        inside = 0;
        leave_jobs();
    }
}
FM_WORK_DEFINE(updates_leave, leave_on_mode_change, FM_PHASE_OVERLAYS);
FM_ON_WORK(FM_CameraStateChanged, updates_leave);

static int page_opened(const struct x70_menu_item *item)
{
    (void)item;
    inside = 1;
    start_error = 0;
    return -1;
}

/* The state changes on the jobs' tasks. Its work only posts the redraw to the
 * UI task, once until it runs, and only while UPDATES or JOIN NETWORK is
 * open: never over live view, playback or another menu. */
X70_SHARED static volatile unsigned int redraw_posted;
static int page_open(void)
{
    return x70_menu_item_active(&FM_updates_page) || x70_menu_item_active(&FM_updates_networks);
}
static void redraw_page(void)
{
    redraw_posted = 0;
    __sync_synchronize();
    if (page_open())
        x70_menu_redraw();
}
static void post_redraw(void)
{
    if (!page_open())
        return;
    if (__sync_bool_compare_and_swap(&redraw_posted, 0, 1) && x70_menu_post(redraw_page) != 0)
        redraw_posted = 0;
}
FM_WORK_DEFINE(updates_redraw, post_redraw, FM_PHASE_OVERLAYS);
FM_ON_WORK(FM_SetupChanged, updates_redraw);

static const struct x70_menu_page FM_updates = {.title = "UPDATES", .initial_key = page_opened};
X70_MENU_ITEM(FM_updates_page, PAGE) = {
    .parent = &ui_setup_menu_node, .key = 0x172, .label = "UPDATES", .page = &FM_updates,
    .input = page_input,
};
X70_MENU_ITEM(FM_updates_version, INFO) = {
    .parent_item = &FM_updates_page, .key = 1, .label = "VERSION", .value_text = version_value,
    .activate = shown_only,
};
X70_MENU_ITEM(FM_updates_wifi, INFO) = {
    .parent_item = &FM_updates_page, .key = 2, .label = "WI-FI", .value_text = wifi_value,
    .activate = shown_only,
};
X70_MENU_ITEM(FM_updates_search, COMMAND) = {
    .parent_item = &FM_updates_page, .key = 3, .label = "SEARCH NETWORKS", .activate = search,
    .visible = search_shown,
};
static const struct x70_menu_page FM_networks = {.title = "JOIN NETWORK"};
X70_MENU_ITEM(FM_updates_networks, PAGE) = {
    .parent_item = &FM_updates_page, .key = 4, .label = "JOIN NETWORK", .page = &FM_networks,
    .visible = networks_shown, .input = networks_input,
};
X70_MENU_ITEM(FM_updates_check, COMMAND) = {
    .parent_item = &FM_updates_page, .key = 5, .label = "CHECK FOR UPDATE", .activate = check,
    .visible = check_shown,
};
X70_MENU_ITEM(FM_updates_state, INFO) = {
    .parent_item = &FM_updates_page, .key = 6, .label = "UPDATE", .value_text = update_value,
    .activate = shown_only,
};
X70_MENU_ITEM(FM_updates_download, COMMAND) = {
    .parent_item = &FM_updates_page, .key = 7, .label = "DOWNLOAD", .activate = ask_download,
    .visible = download_shown,
};
X70_MENU_ITEM(FM_updates_cancel, COMMAND) = {
    .parent_item = &FM_updates_page, .key = 8, .label = "CANCEL", .activate = cancel,
    .visible = cancel_shown,
};
X70_MENU_ITEM(FM_updates_restart, COMMAND) = {
    .parent_item = &FM_updates_page, .key = 9, .label = "RESTART TO UPDATE", .activate = ask_restart,
    .visible = restart_shown,
};
X70_MENU_ITEM(FM_updates_error, INFO) = {
    .parent_item = &FM_updates_page, .key = 10, .label = "ERROR", .value_text = error_value,
    .activate = show_error, .visible = error_shown,
};
#define NETWORK_ROW(n) X70_MENU_ITEM(FM_updates_network_##n, COMMAND) = { \
    .parent_item = &FM_updates_networks, .key = n, .label = "", .label_text = network_label, \
    .value_text = network_value, .activate = join, .visible = network_shown}
NETWORK_ROW(0); NETWORK_ROW(1); NETWORK_ROW(2); NETWORK_ROW(3); NETWORK_ROW(4); NETWORK_ROW(5);
NETWORK_ROW(6); NETWORK_ROW(7); NETWORK_ROW(8); NETWORK_ROW(9); NETWORK_ROW(10); NETWORK_ROW(11);
#undef NETWORK_ROW
