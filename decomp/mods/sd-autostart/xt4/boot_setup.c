/* BOOT SETUP on X-Processor 4 stock-menu bodies without Focalized UI (X-Pro3 2.00 and
 * GFX100S 2.13; ../README.md, "BOOT SETUP row"): SET UP > FUJIMOD SET-UP lists BOOT SETUP,
 * MANUAL or AUTOMATIC, as Focalized UI does on the X-T3, X-T4, X-E4, X-S10 and X70.
 * The page and its row are stock-menu records (lib/menu), as DEVTOOLS and HIDE FILMS are;
 * FUJIMOD SET-UP sits right after DEVTOOLS (key 0x171).
 *
 * The value is the read-only installed state of block 0 (SdAutostart_installedState), unset (-1)
 * until the timer task has read it after boot. These bodies apply a value on every popup cursor
 * move, so the row only stages the cursor and installs or removes at MENU/OK (the catalog's
 * commit), through SdAutostart_request: the same routine, backup gate, message, status file and
 * SETTINGS.JSN entry as the JSON setting. DISP/BACK drops the staged value. Selection is refused
 * until block 0 has been read and while a backup or flash change still runs. */
#include "x70mod.h"
#include "x70_menu.h"
#include "sd_autostart.h"

extern struct x70_menu_node ui_setup_menu_node;

static const struct x70_menu_page fujimod_setup_page = {.title = "FUJIMOD SET-UP"};
X70_MENU_ITEM(fujimod_setup_item, PAGE) = {
    .parent = &ui_setup_menu_node, .key = 0x171, .label = "FUJIMOD SET-UP", .page = &fujimod_setup_page
};

/* 1 + the staged index of the open popup, 0 for none. */
static int boot_setup_staged;

static unsigned int boot_setup_count(const struct x70_menu_item *item) { (void)item; return 2; }
static const char *boot_setup_label(const struct x70_menu_item *item, unsigned int index)
{ (void)item; return index ? "AUTOMATIC" : "MANUAL"; }
static int boot_setup_current(const struct x70_menu_item *item)
{
    (void)item;
    if (boot_setup_staged) return boot_setup_staged - 1;
    return SdAutostart_installedState < 0 ? -1 : SdAutostart_installedState != 0;
}
static void boot_setup_apply(const struct x70_menu_item *item, unsigned int index)
{ (void)item; boot_setup_staged = (int)index + 1; }
static int boot_setup_allowed(const struct x70_menu_item *item, unsigned int index)
{ (void)item; (void)index; return SdAutostart_installedState >= 0 && !SdAutostart_busy; }
static void boot_setup_unstage(const struct x70_menu_item *item) { (void)item; boot_setup_staged = 0; }
static void boot_setup_commit(const struct x70_menu_item *item, unsigned int index)
{
    int want = index != 0;
    (void)item;
    boot_setup_staged = 0;
    if (SdAutostart_installedState < 0 || SdAutostart_busy) return;
    if (SdAutostart_installedState == want) return;
    (void)SdAutostart_request(want, 0);
}

static const struct x70_menu_choices boot_setup_choices = {
    .count = boot_setup_count, .label = boot_setup_label, .current = boot_setup_current,
    .apply = boot_setup_apply, .allowed = boot_setup_allowed,
    .checkpoint = boot_setup_unstage, .restore = boot_setup_unstage, .commit = boot_setup_commit,
};

X70_MENU_ITEM(boot_setup_item, VALUE) = {
    .parent_item = &fujimod_setup_item, .key = 1, .label = "BOOT SETUP",
    .dynamic_choices = &boot_setup_choices, .choice_capacity = 2,
};
